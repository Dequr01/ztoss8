// The memory between Windows' sound and Android's: a ring of frames, as Windows' audio engine has mixed them.
//
// One side fills it: our endpoint plugin (driver/speaker) in audiodg.exe. The other takes frames out, at the pace of
// the phone's loudspeaker: the app (crates/w10m-sound), or in tests the session's host. While nobody does, the plugin
// takes them out itself at the pace of the clock and nobody hears them: a program that plays goes on in any case.
//
// Each side changes only its own part, and trusts nothing that it reads of the other's: numbers of frames only ever
// grow, and what cannot be is taken for "nothing there".
#pragma once
#include <stdint.h>

#include <atomic>

namespace sound {

constexpr uint32_t kMagic = 0x4B505350;  // "PSPK"
constexpr uint32_t kVersion = 1;
constexpr uint32_t kRate = 48000;
constexpr uint32_t kFrames = 16384;  // of the ring, a power of two: 341 ms
constexpr uint32_t kRingAt = 4096;
constexpr uint32_t kPatience = 500;  // ms: a reader who has taken nothing for so long, while sound plays, is none

struct Frame {
    int16_t left, right;
};

struct Shared {
    uint32_t magic, version, rate, frames;  // set by the kernel, once
    std::atomic<uint32_t> full;             // the kernel's: Windows' own volume is at its top

    // The plugin's.
    alignas(64) std::atomic<uint64_t> written;  // frames ever put in
    std::atomic<uint64_t> from;                 // those before are not to be played any more
    std::atomic<uint32_t> running;              // the process that plays; 0: nobody
    std::atomic<uint32_t> turn;                 // one more with each start and stop; what a reader with nothing to do waits for (a futex)

    // The reader's.
    alignas(64) std::atomic<uint64_t> read;     // frames ever taken out (by the plugin when there is no reader)
    std::atomic<uint64_t> read_at;              // when that was: CLOCK_BOOTTIME in ns, which is also Windows' performance counter
    std::atomic<uint32_t> reader;               // 0: none
    std::atomic<uint32_t> latency;              // frames between the ring and the ear
    std::atomic<uint32_t> missing;              // frames that were not there in time, since the session began
};
static_assert(sizeof(Shared) <= kRingAt && std::atomic<uint64_t>::is_always_lock_free);
constexpr uint32_t kSize = kRingAt + kFrames * sizeof(Frame);

inline Frame* ring(Shared* s) { return reinterpret_cast<Frame*>(reinterpret_cast<char*>(s) + kRingAt); }

// What there is to take out now, at most `most`, and where it starts.
struct Piece {
    uint64_t at;
    uint32_t frames;
};
inline Piece piece(const Shared* s, uint32_t most) {
    const uint64_t written = s->written.load(std::memory_order_acquire);
    uint64_t at = s->read.load(std::memory_order_relaxed);
    if (const uint64_t from = s->from.load(std::memory_order_relaxed); at < from) at = from;
    if (at > written || written - at > kFrames) return {written, 0};
    return {at, written - at < most ? static_cast<uint32_t>(written - at) : most};
}

// The device \Device\PntSpeaker.
constexpr uint32_t kMap = 0x00228004;   // a Shared for the caller: {uint64_t address} out
constexpr uint32_t kTurn = 0x00228008;  // `turn` has changed

}  // namespace sound
