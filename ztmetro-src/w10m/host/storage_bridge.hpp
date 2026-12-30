// Unified user folders, .w10p pack header/index inspection & unpack helper,
// and lightweight HTTP :8080 Web Device Portal for .appx/.msix/.xap sideloading and file transfer.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

namespace ztos::w10m {

struct W10pHeaderInfo {
    bool valid = false;
    uint64_t file_size = 0;
    uint64_t index_offset = 0;
    uint64_t index_size = 0;
    std::string sha256_hex;
};

// Inspect W10MPAK1 footer (last 56 bytes: magic[8] + offset u64 + size u64 + sha256[32]).
W10pHeaderInfo inspect_w10p_pack(const std::string& path);

class StorageBridge {
public:
    StorageBridge() = default;
    ~StorageBridge();

    StorageBridge(const StorageBridge&) = delete;
    StorageBridge& operator=(const StorageBridge&) = delete;

    // Ensure drive dir exists and link unified user folders (~/Downloads, ~/Pictures, ~/Music, ~/Documents).
    bool setup_unified_folders(const std::string& drive_dir, const std::string& home_dir);

    // Start HTTP portal on port (default 8080) for file transfer & .appx/.msix/.xap sideloading.
    void start_portal(const std::string& drive_dir, uint16_t port,
                      std::function<void(const std::string&)> on_sideload);
    void stop();

private:
    void portal_loop(std::string drive_dir, uint16_t port);

    std::atomic<bool> stop_{false};
    int listen_fd_ = -1;
    std::thread th_;
    std::function<void(const std::string&)> on_sideload_;
};

}  // namespace ztos::w10m
