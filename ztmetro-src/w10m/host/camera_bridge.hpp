// V4L2 camera bridge for pocketnt PCAM shared memory (auto-discovers /dev/video*).
#pragma once

#include "protocol.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ztos::w10m {

struct CamInfo {
    std::string dev_path;
    int facing = 0;  // 0 back, 1 front
    int turn = 0;
    std::vector<std::pair<int, int>> sizes;
};

class CameraBridge {
public:
    CameraBridge() = default;
    ~CameraBridge();

    CameraBridge(const CameraBridge&) = delete;
    CameraBridge& operator=(const CameraBridge&) = delete;

    void init(SocketClient* sock);
    void report_caps();
    void handle_request(const CameraReq& req, int fd);
    void shutdown();

private:
    void discover();
    void stream_loop(uint32_t stream, uint32_t facing, uint32_t w, uint32_t h, uint32_t fps);

    SocketClient* sock_ = nullptr;
    std::vector<CamInfo> cams_;

    std::mutex mu_;
    int shm_fd_ = -1;
    CameraShared* shm_ = nullptr;
    std::atomic<bool> stop_{false};
    std::atomic<uint32_t> active_stream_{0};
    std::thread th_;
    uint64_t next_pic_num_ = 1;
};

}  // namespace ztos::w10m
