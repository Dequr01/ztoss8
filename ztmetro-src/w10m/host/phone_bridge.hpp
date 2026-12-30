// Battery, timezone, and Wi-Fi/network state bridge (sysfs + NetworkManager CLI).
// Zero device hardcoding: scans /sys/class/power_supply/* and uses nmcli when available.
#pragma once

#include "protocol.hpp"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

namespace ztos::w10m {

class PhoneBridge {
public:
    PhoneBridge() = default;
    ~PhoneBridge();

    PhoneBridge(const PhoneBridge&) = delete;
    PhoneBridge& operator=(const PhoneBridge&) = delete;

    void start(SocketClient* sock);
    void stop();
    void force_sync_all();
    void handle_wifi_action(const std::string& arg);

private:
    void loop();
    void poll_battery();
    void poll_timezone();
    void poll_network();
    void poll_wifi();
    void poll_ril();

    SocketClient* sock_ = nullptr;
    std::atomic<bool> stop_{false};
    std::atomic<bool> wifi_scan_req_{false};
    std::thread th_;

    int last_batt_ = -999;
    bool last_plugged_ = false;
    bool last_charging_ = false;
    std::string last_tz_;
    std::string last_net_sig_;
    uint32_t net_change_ = 0;
    std::string last_ril_sig_;
};

}  // namespace ztos::w10m
