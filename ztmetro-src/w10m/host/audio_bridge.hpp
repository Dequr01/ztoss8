// PipeWire audio bridge for pocketnt PSPK (speaker) and PMIC (microphone) shared rings.
// Connects to default PipeWire graph (automatically routed through ztos-soundd / ztos-eq / BT).
#pragma once

#include "protocol.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>

namespace ztos::w10m {

class AudioBridge {
public:
    AudioBridge() = default;
    ~AudioBridge();

    AudioBridge(const AudioBridge&) = delete;
    AudioBridge& operator=(const AudioBridge&) = delete;

    void attach_speaker(int fd, bool playing);
    void attach_mic(int fd, bool recording);
    void set_speaker_playing(bool playing);
    void set_mic_recording(bool recording);
    void shutdown();

private:
    void speaker_loop();
    void mic_loop();

    std::mutex mu_;

    // Speaker ring
    int spk_fd_ = -1;
    SpeakerShared* spk_ = nullptr;
    std::atomic<bool> spk_playing_{false};
    std::atomic<bool> spk_stop_{false};
    std::thread spk_th_;

    // Mic ring
    int mic_fd_ = -1;
    MicShared* mic_ = nullptr;
    std::atomic<bool> mic_recording_{false};
    std::atomic<bool> mic_stop_{false};
    std::thread mic_th_;
};

}  // namespace ztos::w10m
