// Localhost HTTP/JSON IPC bridge (127.0.0.1:47100) connecting native W10M UWP apps
// (Phone+, Messages+, Sound+, Music+) to headless Linux daemons (modemd, ztos-soundd, BlueZ, zroovd).
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace ztos::w10m {

class IpcBridge {
public:
    IpcBridge() = default;
    ~IpcBridge();

    IpcBridge(const IpcBridge&) = delete;
    IpcBridge& operator=(const IpcBridge&) = delete;

    // Called when an incoming cellular call arrives so host wakes the display and launches Phone+.
    void set_incoming_call_cb(std::function<void(const std::string& number)> cb) {
        on_incoming_call_ = std::move(cb);
    }

    bool start(uint16_t port = 47100);
    void stop();

    // Pure route dispatcher (public for unit/smoke testing).
    static std::string dispatch_route(const std::string& method, const std::string& path,
                                      const std::string& body, int& http_status);

private:
    void server_loop(uint16_t port);
    void modem_watch_loop();

    std::atomic<bool> stop_{false};
    int listen_fd_ = -1;
    std::thread server_th_;
    std::thread modem_th_;
    std::function<void(const std::string&)> on_incoming_call_;
};

}  // namespace ztos::w10m
