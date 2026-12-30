#include "audio_bridge.hpp"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace ztos::w10m {

namespace {

uint64_t now_boottime_ns() {
    timespec ts{};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000000000ULL + static_cast<uint64_t>(ts.tv_nsec);
}

inline AudioFrame* spk_ring(SpeakerShared* s) {
    return reinterpret_cast<AudioFrame*>(reinterpret_cast<char*>(s) + kAudioRingAt);
}

inline AudioFrame* mic_ring(MicShared* s) {
    return reinterpret_cast<AudioFrame*>(reinterpret_cast<char*>(s) + kAudioRingAt);
}

struct PwSpeakerCtx {
    pw_thread_loop* loop = nullptr;
    pw_stream* stream = nullptr;
    SpeakerShared* shared = nullptr;
    std::atomic<bool>* playing = nullptr;
};

void on_spk_process(void* userdata) {
    auto* ctx = static_cast<PwSpeakerCtx*>(userdata);
    pw_buffer* b = pw_stream_dequeue_buffer(ctx->stream);
    if (!b) return;
    spa_buffer* sb = b->buffer;
    if (!sb->datas[0].data) {
        pw_stream_queue_buffer(ctx->stream, b);
        return;
    }

    auto* dst = static_cast<AudioFrame*>(sb->datas[0].data);
    const uint32_t max_frames = sb->datas[0].maxsize / sizeof(AudioFrame);
    const uint32_t want = b->requested ? static_cast<uint32_t>(std::min<uint64_t>(b->requested, max_frames)) : max_frames;

    SpeakerShared* s = ctx->shared;
    if (!s || s->magic != kSpeakerMagic || !ctx->playing->load(std::memory_order_relaxed)) {
        std::memset(dst, 0, want * sizeof(AudioFrame));
    } else {
        const uint64_t written = s->written.load(std::memory_order_acquire);
        uint64_t at = s->read.load(std::memory_order_relaxed);
        const uint64_t from = s->from.load(std::memory_order_relaxed);
        if (at < from) at = from;
        if (at > written || written - at > kAudioRingFrames) {
            at = written;
        }
        const uint32_t avail = static_cast<uint32_t>(std::min<uint64_t>(written - at, want));
        AudioFrame* ring = spk_ring(s);
        for (uint32_t i = 0; i < avail; ++i) {
            dst[i] = ring[(at + i) & (kAudioRingFrames - 1)];
        }
        if (avail < want) {
            std::memset(dst + avail, 0, (want - avail) * sizeof(AudioFrame));
            s->missing.fetch_add(want - avail, std::memory_order_relaxed);
        }
        s->read.store(at + avail, std::memory_order_release);
        s->read_at.store(now_boottime_ns(), std::memory_order_relaxed);
        s->reader.store(1, std::memory_order_relaxed);
        s->latency.store(want, std::memory_order_relaxed);
    }

    sb->datas[0].chunk->offset = 0;
    sb->datas[0].chunk->stride = sizeof(AudioFrame);
    sb->datas[0].chunk->size = want * sizeof(AudioFrame);
    pw_stream_queue_buffer(ctx->stream, b);
}

const pw_stream_events kSpkEvents = {
    .version = PW_VERSION_STREAM_EVENTS,
    .process = on_spk_process,
};

struct PwMicCtx {
    pw_thread_loop* loop = nullptr;
    pw_stream* stream = nullptr;
    MicShared* shared = nullptr;
    std::atomic<bool>* recording = nullptr;
};

void on_mic_process(void* userdata) {
    auto* ctx = static_cast<PwMicCtx*>(userdata);
    pw_buffer* b = pw_stream_dequeue_buffer(ctx->stream);
    if (!b) return;
    spa_buffer* sb = b->buffer;
    MicShared* m = ctx->shared;
    if (sb->datas[0].data && m && m->magic == kMicMagic && ctx->recording->load(std::memory_order_relaxed)) {
        const auto* src = reinterpret_cast<const AudioFrame*>(
            static_cast<const uint8_t*>(sb->datas[0].data) + sb->datas[0].chunk->offset);
        const uint32_t frames = sb->datas[0].chunk->size / sizeof(AudioFrame);
        uint64_t at = m->written.load(std::memory_order_relaxed);
        AudioFrame* ring = mic_ring(m);
        for (uint32_t i = 0; i < frames; ++i) {
            ring[(at + i) & (kAudioRingFrames - 1)] = src[i];
        }
        m->written.store(at + frames, std::memory_order_release);
        m->written_at.store(now_boottime_ns(), std::memory_order_relaxed);
        m->writer.store(1, std::memory_order_relaxed);
    }
    pw_stream_queue_buffer(ctx->stream, b);
}

const pw_stream_events kMicEvents = {
    .version = PW_VERSION_STREAM_EVENTS,
    .process = on_mic_process,
};

}  // namespace

AudioBridge::~AudioBridge() {
    shutdown();
}

void AudioBridge::attach_speaker(int fd, bool playing) {
    if (fd >= 0) {
        std::lock_guard<std::mutex> lk(mu_);
        if (spk_) {
            spk_stop_.store(true);
            if (spk_th_.joinable()) spk_th_.join();
            ::munmap(spk_, kSpeakerSize);
            spk_ = nullptr;
        }
        if (spk_fd_ >= 0) ::close(spk_fd_);
        void* map = ::mmap(nullptr, kSpeakerSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (map == MAP_FAILED) {
            ::close(fd);
            spk_fd_ = -1;
            return;
        }
        spk_fd_ = fd;
        spk_ = static_cast<SpeakerShared*>(map);
        spk_stop_.store(false);
        spk_playing_.store(playing);
        spk_th_ = std::thread(&AudioBridge::speaker_loop, this);
    } else {
        set_speaker_playing(playing);
    }
}

void AudioBridge::attach_mic(int fd, bool recording) {
    if (fd >= 0) {
        std::lock_guard<std::mutex> lk(mu_);
        if (mic_) {
            mic_stop_.store(true);
            if (mic_th_.joinable()) mic_th_.join();
            ::munmap(mic_, kMicSize);
            mic_ = nullptr;
        }
        if (mic_fd_ >= 0) ::close(mic_fd_);
        void* map = ::mmap(nullptr, kMicSize, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (map == MAP_FAILED) {
            ::close(fd);
            mic_fd_ = -1;
            return;
        }
        mic_fd_ = fd;
        mic_ = static_cast<MicShared*>(map);
        mic_stop_.store(false);
        mic_recording_.store(recording);
        mic_th_ = std::thread(&AudioBridge::mic_loop, this);
    } else {
        set_mic_recording(recording);
    }
}

void AudioBridge::set_speaker_playing(bool playing) {
    spk_playing_.store(playing);
}

void AudioBridge::set_mic_recording(bool recording) {
    mic_recording_.store(recording);
}

void AudioBridge::shutdown() {
    spk_stop_.store(true);
    mic_stop_.store(true);
    if (spk_th_.joinable()) spk_th_.join();
    if (mic_th_.joinable()) mic_th_.join();
    std::lock_guard<std::mutex> lk(mu_);
    if (spk_) {
        spk_->reader.store(0, std::memory_order_relaxed);
        ::munmap(spk_, kSpeakerSize);
        spk_ = nullptr;
    }
    if (spk_fd_ >= 0) { ::close(spk_fd_); spk_fd_ = -1; }
    if (mic_) {
        mic_->writer.store(0, std::memory_order_relaxed);
        ::munmap(mic_, kMicSize);
        mic_ = nullptr;
    }
    if (mic_fd_ >= 0) { ::close(mic_fd_); mic_fd_ = -1; }
}

void AudioBridge::speaker_loop() {
    pw_init(nullptr, nullptr);
    PwSpeakerCtx ctx{};
    ctx.shared = spk_;
    ctx.playing = &spk_playing_;
    ctx.loop = pw_thread_loop_new("w10m-speaker", nullptr);
    if (!ctx.loop) return;

    pw_thread_loop_lock(ctx.loop);
    auto* props = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio",
        PW_KEY_MEDIA_CATEGORY, "Playback",
        PW_KEY_MEDIA_ROLE, "Multimedia",
        PW_KEY_NODE_NAME, "ztos-w10m-speaker",
        PW_KEY_NODE_DESCRIPTION, "ztOS Windows 10 Mobile",
        nullptr);
    ctx.stream = pw_stream_new_simple(pw_thread_loop_get_loop(ctx.loop),
                                      "w10m-speaker", props, &kSpkEvents, &ctx);

    uint8_t buf[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));
    spa_audio_info_raw info{};
    info.format = SPA_AUDIO_FORMAT_S16;
    info.channels = 2;
    info.rate = kAudioRate;
    const spa_pod* params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};

    if (ctx.stream && pw_stream_connect(ctx.stream, PW_DIRECTION_OUTPUT, PW_ID_ANY,
                                        static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT |
                                                                     PW_STREAM_FLAG_MAP_BUFFERS |
                                                                     PW_STREAM_FLAG_RT_PROCESS),
                                        params, 1) == 0) {
        std::fprintf(stderr, "[w10m-audio] speaker stream connected via PipeWire\n");
        pw_thread_loop_start(ctx.loop);
        pw_thread_loop_unlock(ctx.loop);
        while (!spk_stop_.load()) ::usleep(50000);
        pw_thread_loop_lock(ctx.loop);
        pw_thread_loop_stop(ctx.loop);
    }
    if (ctx.stream) pw_stream_destroy(ctx.stream);
    pw_thread_loop_unlock(ctx.loop);
    pw_thread_loop_destroy(ctx.loop);
}

void AudioBridge::mic_loop() {
    pw_init(nullptr, nullptr);
    PwMicCtx ctx{};
    ctx.shared = mic_;
    ctx.recording = &mic_recording_;
    ctx.loop = pw_thread_loop_new("w10m-mic", nullptr);
    if (!ctx.loop) return;

    pw_thread_loop_lock(ctx.loop);
    auto* props = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio",
        PW_KEY_MEDIA_CATEGORY, "Capture",
        PW_KEY_MEDIA_ROLE, "Communication",
        PW_KEY_NODE_NAME, "ztos-w10m-mic",
        PW_KEY_NODE_DESCRIPTION, "ztOS Windows 10 Mobile Mic",
        nullptr);
    ctx.stream = pw_stream_new_simple(pw_thread_loop_get_loop(ctx.loop),
                                      "w10m-mic", props, &kMicEvents, &ctx);

    uint8_t buf[1024];
    spa_pod_builder b = SPA_POD_BUILDER_INIT(buf, sizeof(buf));
    spa_audio_info_raw info{};
    info.format = SPA_AUDIO_FORMAT_S16;
    info.channels = 2;
    info.rate = kAudioRate;
    const spa_pod* params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};

    if (ctx.stream && pw_stream_connect(ctx.stream, PW_DIRECTION_INPUT, PW_ID_ANY,
                                        static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT |
                                                                     PW_STREAM_FLAG_MAP_BUFFERS |
                                                                     PW_STREAM_FLAG_RT_PROCESS),
                                        params, 1) == 0) {
        std::fprintf(stderr, "[w10m-audio] mic stream connected via PipeWire\n");
        pw_thread_loop_start(ctx.loop);
        pw_thread_loop_unlock(ctx.loop);
        while (!mic_stop_.load()) ::usleep(50000);
        pw_thread_loop_lock(ctx.loop);
        pw_thread_loop_stop(ctx.loop);
    }
    if (ctx.stream) pw_stream_destroy(ctx.stream);
    pw_thread_loop_unlock(ctx.loop);
    pw_thread_loop_destroy(ctx.loop);
}

}  // namespace ztos::w10m
