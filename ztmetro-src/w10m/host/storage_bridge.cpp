#include "storage_bridge.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace ztos::w10m {

namespace fs = std::filesystem;

W10pHeaderInfo inspect_w10p_pack(const std::string& path) {
    W10pHeaderInfo info;
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return info;
    const auto sz = f.tellg();
    if (sz < 56) return info;
    info.file_size = static_cast<uint64_t>(sz);

    uint8_t tail[56] = {};
    f.seekg(static_cast<std::streamoff>(info.file_size - 56), std::ios::beg);
    f.read(reinterpret_cast<char*>(tail), sizeof(tail));
    if (!f || std::memcmp(tail, "W10MPAK1", 8) != 0) return info;

    std::memcpy(&info.index_offset, tail + 8, 8);
    std::memcpy(&info.index_size, tail + 16, 8);
    if (info.index_offset + info.index_size > info.file_size - 56) return info;

    static constexpr char kHex[] = "0123456789abcdef";
    info.sha256_hex.reserve(64);
    for (int i = 0; i < 32; ++i) {
        uint8_t b = tail[24 + i];
        info.sha256_hex.push_back(kHex[b >> 4]);
        info.sha256_hex.push_back(kHex[b & 0xF]);
    }
    info.valid = true;
    return info;
}

StorageBridge::~StorageBridge() {
    stop();
}

bool StorageBridge::setup_unified_folders(const std::string& drive_dir, const std::string& home_dir) {
    std::error_code ec;
    const fs::path pub = fs::path(drive_dir) / "Data" / "Users" / "Public";
    fs::create_directories(pub, ec);
    if (ec) {
        std::fprintf(stderr, "[w10m-storage] cannot create %s: %s\n", pub.c_str(), ec.message().c_str());
        return false;
    }

    const std::pair<const char*, const char*> links[] = {
        {"Downloads", "Downloads"},
        {"Pictures", "Pictures"},
        {"Music", "Music"},
        {"Documents", "Documents"},
    };
    for (const auto& [lin, win] : links) {
        fs::path src = fs::path(home_dir) / lin;
        fs::path dst = pub / win;
        fs::create_directories(src, ec);
        if (fs::is_symlink(dst, ec)) continue;
        if (fs::exists(dst, ec)) continue;  // preserve existing W10M folder contents
        fs::create_directory_symlink(src, dst, ec);
        if (!ec) {
            std::fprintf(stderr, "[w10m-storage] linked %s -> %s\n", dst.c_str(), src.c_str());
        }
    }
    return true;
}

void StorageBridge::start_portal(const std::string& drive_dir, uint16_t port,
                                 std::function<void(const std::string&)> on_sideload) {
    stop();
    on_sideload_ = std::move(on_sideload);
    stop_.store(false);
    th_ = std::thread(&StorageBridge::portal_loop, this, drive_dir, port);
}

void StorageBridge::stop() {
    stop_.store(true);
    if (listen_fd_ >= 0) {
        ::shutdown(listen_fd_, SHUT_RDWR);
        ::close(listen_fd_);
        listen_fd_ = -1;
    }
    if (th_.joinable()) th_.join();
}

void StorageBridge::portal_loop(std::string drive_dir, uint16_t port) {
    int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return;
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 || ::listen(fd, 8) < 0) {
        ::close(fd);
        std::fprintf(stderr, "[w10m-portal] cannot bind :%u\n", port);
        return;
    }
    listen_fd_ = fd;
    std::fprintf(stderr, "[w10m-portal] listening on http://0.0.0.0:%u (sideload + file transfer)\n", port);

    const fs::path drop_dir = fs::path(drive_dir) / "Data" / "Users" / "Public" / "Downloads";
    std::error_code ec;
    fs::create_directories(drop_dir, ec);

    while (!stop_.load()) {
        pollfd pfd{fd, POLLIN, 0};
        if (::poll(&pfd, 1, 250) <= 0) continue;
        int cfd = ::accept4(fd, nullptr, nullptr, SOCK_CLOEXEC);
        if (cfd < 0) continue;

        char hdr[4096];
        ssize_t n = ::recv(cfd, hdr, sizeof(hdr) - 1, 0);
        if (n <= 0) { ::close(cfd); continue; }
        hdr[n] = '\0';

        std::string req(hdr, static_cast<size_t>(n));
        if (req.rfind("GET / ", 0) == 0 || req.rfind("GET /index", 0) == 0) {
            std::ostringstream body;
            body << "<html><body><h2>ztOS W10M Device Portal</h2>"
                 << "<p>POST raw .appx/.msix/.xap bytes to <code>/install?name=app.appx</code></p>"
                 << "<p>GET <code>/health</code> for JSON status</p></body></html>";
            std::string b = body.str();
            std::ostringstream resp;
            resp << "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: "
                 << b.size() << "\r\nConnection: close\r\n\r\n" << b;
            std::string r = resp.str();
            [[maybe_unused]] ssize_t s = ::send(cfd, r.data(), r.size(), MSG_NOSIGNAL);
        } else if (req.rfind("GET /health", 0) == 0) {
            const std::string b = "{\"ok\":true,\"portal\":\"ztos-w10m\"}";
            std::ostringstream resp;
            resp << "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                 << b.size() << "\r\nConnection: close\r\n\r\n" << b;
            std::string r = resp.str();
            [[maybe_unused]] ssize_t s = ::send(cfd, r.data(), r.size(), MSG_NOSIGNAL);
        } else if (req.rfind("POST /install", 0) == 0) {
            size_t header_end = req.find("\r\n\r\n");
            std::string name = "sideload.appx";
            size_t npos = req.find("name=");
            if (npos != std::string::npos && npos < req.find('\r')) {
                size_t end = req.find_first_of(" &\r\n", npos + 5);
                std::string cand = req.substr(npos + 5, end - (npos + 5));
                if (cand.find('/') == std::string::npos && cand.find("..") == std::string::npos && !cand.empty())
                    name = cand;
            }
            size_t content_len = 0;
            if (size_t cl = req.find("Content-Length:"); cl != std::string::npos)
                content_len = std::strtoull(req.c_str() + cl + 15, nullptr, 10);

            fs::path out_path = drop_dir / name;
            std::ofstream out(out_path, std::ios::binary);
            size_t written = 0;
            if (header_end != std::string::npos) {
                const char* body_start = hdr + header_end + 4;
                size_t have = static_cast<size_t>(n) - (header_end + 4);
                out.write(body_start, static_cast<std::streamsize>(have));
                written += have;
            }
            char buf[8192];
            while (content_len == 0 || written < content_len) {
                ssize_t rn = ::recv(cfd, buf, sizeof(buf), 0);
                if (rn <= 0) break;
                out.write(buf, rn);
                written += static_cast<size_t>(rn);
            }
            out.close();

            if (on_sideload_ && written > 0) {
                on_sideload_("C:\\Data\\Users\\Public\\Downloads\\" + name);
            }
            std::string b = "{\"ok\":true,\"saved\":\"" + name + "\",\"bytes\":" + std::to_string(written) + "}";
            std::ostringstream resp;
            resp << "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                 << b.size() << "\r\nConnection: close\r\n\r\n" << b;
            std::string r = resp.str();
            [[maybe_unused]] ssize_t s = ::send(cfd, r.data(), r.size(), MSG_NOSIGNAL);
        } else {
            const char* r404 = "HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\nConnection: close\r\n\r\nNot Found";
            [[maybe_unused]] ssize_t s = ::send(cfd, r404, std::strlen(r404), MSG_NOSIGNAL);
        }
        ::close(cfd);
    }
}

}  // namespace ztos::w10m
