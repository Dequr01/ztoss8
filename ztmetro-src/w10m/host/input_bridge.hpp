// libinput + libudev touch/key bridge and ff-memless haptics driver.
// Tracks active multi-touch contacts per slot, coalesces motion (>=8 ms), and emits exact
// pocketnt touch_line() protocol frames: T <ms> <count> [<id> <d|m|u|c> <x> <y>]...
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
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

    // Power-key callback (called on press/release so host toggles screen sleep/wake + sends P to W10M).
    void set_power_callback(std::function<void(bool down)> cb) { on_power_ = std::move(cb); }

    bool start(DrmDisplay* display, SocketClient* sock);
    void stop();

    // Haptics (strength 0 = stop, >0 = buzz via ff-memless).
    void set_vibration(int strength);

private:
    void loop();
    void find_haptics_device();
    void adjust_volume_screen_off(int delta_pct);
    void flush_touch(int changed_slot, char changed_state, int cx, int cy);

    DrmDisplay* display_ = nullptr;
    SocketClient* sock_ = nullptr;
    std::function<void(bool down)> on_power_;

    std::atomic<bool> stop_{false};
    std::thread th_;
    int wake_fd_ = -1;

    // Active touch slots (slot_id -> {w10m_x, w10m_y})
    std::mutex touch_mu_;
    std::map<int, std::pair<int, int>> active_;
    uint64_t last_motion_ms_ = 0;

    // Force-feedback haptics
    int ff_fd_ = -1;
    int ff_effect_id_ = -1;
    int active_vib_ = 0;
};

}  // namespace ztos::w10m
