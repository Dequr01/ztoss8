// libinput + libudev touch/key bridge and ff-memless haptics driver.
// Device-agnostic: auto-discovers touchscreens, key devices, and force-feedback motors via udev.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace ztos::w10m {

class DrmDisplay;
class SocketClient;

class InputBridge {
public:
    InputBridge() = default;
    ~InputBridge();

    InputBridge(const InputBridge&) = delete;
    InputBridge& operator=(const InputBridge&) = delete;

    // Power-key callback (called on short press so host can toggle screen sleep/wake + send P/L to W10M).
    void set_power_callback(std::function<void(bool down)> cb) { on_power_ = std::move(cb); }

    bool start(DrmDisplay* display, SocketClient* sock);
    void stop();

    // Haptics (strength 0 = stop, >0 = buzz via ff-memless or fallback).
    void set_vibration(int strength);

private:
    void loop();
    void find_haptics_device();
    void adjust_volume_screen_off(int delta_pct);

    DrmDisplay* display_ = nullptr;
    SocketClient* sock_ = nullptr;
    std::function<void(bool down)> on_power_;

    std::atomic<bool> stop_{false};
    std::thread th_;
    int wake_fd_ = -1;

    // Force-feedback haptics
    int ff_fd_ = -1;
    int ff_effect_id_ = -1;
    int active_vib_ = 0;
};

}  // namespace ztos::w10m
