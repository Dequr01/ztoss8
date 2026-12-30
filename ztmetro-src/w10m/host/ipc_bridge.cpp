#include "ipc_bridge.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

namespace ztos::w10m {

namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (unsigned char c : s) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') continue;
        else if (c == '\t') out += "\\t";
        else if (c >= 0x20) out.push_back(static_cast<char>(c));
    }
    return out;
}

std::string read_file_str(const std::string& path) {
    std::ifstream f(path);
    if (!f) return {};
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string query_unix_socket(const std::string& sock_path, const std::string& cmd, int timeout_ms = 500) {
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return {};
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (sock_path.size() >= sizeof(addr.sun_path)) {
        ::close(fd);
        return {};
    }
    std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        return {};
    }
    std::string line = cmd + "\n";
    [[maybe_unused]] ssize_t s = ::send(fd, line.data(), line.size(), MSG_NOSIGNAL);

    std::string reply;
    pollfd pfd{fd, POLLIN, 0};
    if (::poll(&pfd, 1, timeout_ms) > 0) {
        char buf[4096];
        ssize_t n = ::recv(fd, buf, sizeof(buf) - 1, 0);
        if (n > 0) reply.assign(buf, static_cast<size_t>(n));
    }
    ::close(fd);
    return reply;
}

std::string run_cmd_out(const std::string& cmd) {
    std::string out;
    FILE* p = ::popen(cmd.c_str(), "r");
    if (!p) return out;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), p)) out += buf;
    ::pclose(p);
    return out;
}

std::string home_path(const char* rel) {
    const char* h = std::getenv("HOME");
    return std::string(h ? h : "/home/zerone") + "/" + rel;
}

std::string soundd_sock() {
    const char* rt = std::getenv("XDG_RUNTIME_DIR");
    return std::string(rt ? rt : "/run/user/1000") + "/ztos-soundd.sock";
}

std::string modemd_sock() {
    return "/run/ztos-modemd.sock";
}

std::string zroovd_sock() {
    const char* rt = std::getenv("XDG_RUNTIME_DIR");
    return std::string(rt ? rt : "/run/user/1000") + "/zroovd.sock";
}

}  // namespace

std::string IpcBridge::dispatch_route(const std::string& method, const std::string& path,
                                      const std::string& body, int& http_status) {
    http_status = 200;

    if (method == "GET" && path == "/api/health") {
        return "{\"ok\":true,\"service\":\"ztos-w10m-ipc\",\"version\":1}";
    }

    // ---- Phone / Modem (modemd) ----
    if (path == "/api/phone/status") {
        std::string r = query_unix_socket(modemd_sock(), "STATUS");
        if (r.empty()) return "{\"ok\":false,\"state\":\"unavailable\",\"raw\":\"\"}";
        return "{\"ok\":true,\"raw\":\"" + json_escape(r) + "\"}";
    }
    if (method == "POST" && path == "/api/phone/dial") {
        std::string r = query_unix_socket(modemd_sock(), "DIAL " + body);
        return "{\"ok\":" + std::string(r.empty() ? "false" : "true") + ",\"reply\":\"" + json_escape(r) + "\"}";
    }
    if (method == "POST" && path == "/api/phone/answer") {
        std::string r = query_unix_socket(modemd_sock(), "ANSWER");
        return "{\"ok\":" + std::string(r.empty() ? "false" : "true") + ",\"reply\":\"" + json_escape(r) + "\"}";
    }
    if (method == "POST" && path == "/api/phone/hangup") {
        std::string r = query_unix_socket(modemd_sock(), "HANGUP");
        return "{\"ok\":" + std::string(r.empty() ? "false" : "true") + ",\"reply\":\"" + json_escape(r) + "\"}";
    }

    // ---- Messages / SMS (modemd) ----
    if (path == "/api/sms/list") {
        std::string r = query_unix_socket(modemd_sock(), "SMS_LIST");
        if (r.empty()) return "{\"ok\":true,\"messages\":[]}";
        return "{\"ok\":true,\"raw\":\"" + json_escape(r) + "\"}";
    }
    if (method == "POST" && path == "/api/sms/send") {
        std::string r = query_unix_socket(modemd_sock(), "SMS_SEND " + body);
        return "{\"ok\":" + std::string(r.empty() ? "false" : "true") + ",\"reply\":\"" + json_escape(r) + "\"}";
    }

    // ---- Sound / EQ (ztos-soundd) ----
    if (method == "GET" && path == "/api/sound/config") {
        std::string cfg = read_file_str(home_path(".config/ztmetro/sound.json"));
        if (!cfg.empty()) return cfg;
        std::string r = query_unix_socket(soundd_sock(), "status");
        return r.empty() ? "{\"ok\":false,\"error\":\"soundd_unavailable\"}" : r;
    }
    if (method == "POST" && path == "/api/sound/cmd") {
        std::string r = query_unix_socket(soundd_sock(), body);
        return r.empty() ? "{\"ok\":false,\"error\":\"soundd_unavailable\"}" : r;
    }

    // ---- Bluetooth (BlueZ via bluetoothctl) ----
    if (method == "GET" && path == "/api/bt/devices") {
        std::string out = run_cmd_out("bluetoothctl devices 2>/dev/null");
        std::ostringstream js;
        js << "{\"ok\":true,\"devices\":[";
        std::istringstream is(out);
        std::string line;
        bool first = true;
        while (std::getline(is, line)) {
            if (line.rfind("Device ", 0) != 0) continue;
            size_t sp = line.find(' ', 7);
            if (sp == std::string::npos) continue;
            std::string mac = line.substr(7, sp - 7);
            std::string name = line.substr(sp + 1);
            if (!first) js << ",";
            first = false;
            js << "{\"mac\":\"" << json_escape(mac) << "\",\"name\":\"" << json_escape(name) << "\"}";
        }
        js << "]}";
        return js.str();
    }
    if (method == "POST" && path == "/api/bt/connect") {
        // Basic MAC validation: allow only hex digits and colons.
        bool safe = body.size() == 17;
        for (char c : body) {
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f') || c == ':'))
                safe = false;
        }
        if (!safe) {
            http_status = 400;
            return "{\"ok\":false,\"error\":\"invalid_mac\"}";
        }
        std::string out = run_cmd_out("bluetoothctl connect " + body + " 2>&1");
        return "{\"ok\":true,\"reply\":\"" + json_escape(out) + "\"}";
    }

    // ---- Music (zroovd) ----
    if (method == "GET" && path == "/api/music/status") {
        std::string r = query_unix_socket(zroovd_sock(), "{\"cmd\":\"state\"}");
        return r.empty() ? "{\"ok\":false,\"error\":\"zroovd_unavailable\"}" : r;
    }
    if (method == "POST" && path == "/api/music/cmd") {
        std::string r = query_unix_socket(zroovd_sock(), body, 4000);
        return r.empty() ? "{\"ok\":false,\"error\":\"zroovd_unavailable\"}" : r;
    }

    http_status = 404;
    return "{\"ok\":false,\"error\":\"not_found\"}";
}

IpcBridge::~IpcBridge() {
    stop();
}

bool IpcBridge::start(uint16_t port) {
    stop();
    stop_.store(false);
    server_th_ = std::thread(&IpcBridge::server_loop, this, port);
    modem_th_ = std::thread(&IpcBridge::modem_watch_loop, this);
    return true;
}

void IpcBridge::stop() {
    stop_.store(true);
    if (listen_fd_ >= 0) {
        ::shutdown(listen_fd_, SHUT_RDWR);
        ::close(listen_fd_);
        listen_fd_ = -1;
    }
    if (server_th_.joinable()) server_th_.join();
    if (modem_th_.joinable()) modem_th_.join();
}

void IpcBridge::server_loop(uint16_t port) {
    int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return;
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // strictly localhost only
    addr.sin_port = htons(port);
    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 || ::listen(fd, 16) < 0) {
        ::close(fd);
        std::fprintf(stderr, "[w10m-ipc] cannot bind 127.0.0.1:%u\n", port);
        return;
    }
    listen_fd_ = fd;
    std::fprintf(stderr, "[w10m-ipc] daemon bridge listening on http://127.0.0.1:%u\n", port);

    while (!stop_.load()) {
        pollfd pfd{fd, POLLIN, 0};
        if (::poll(&pfd, 1, 200) <= 0) continue;
        int cfd = ::accept4(fd, nullptr, nullptr, SOCK_CLOEXEC);
        if (cfd < 0) continue;

        char buf[8192];
        ssize_t n = ::recv(cfd, buf, sizeof(buf) - 1, 0);
        if (n <= 0) { ::close(cfd); continue; }
        buf[n] = '\0';

        std::string req(buf, static_cast<size_t>(n));
        size_t line_end = req.find("\r\n");
        std::string first = (line_end == std::string::npos) ? req : req.substr(0, line_end);
        std::istringstream fl(first);
        std::string method, path;
        fl >> method >> path;

        std::string body;
        if (size_t hend = req.find("\r\n\r\n"); hend != std::string::npos) {
            body = req.substr(hend + 4);
        }

        int status = 200;
        std::string json = dispatch_route(method, path, body, status);
        const char* st_text = status == 200 ? "OK" : (status == 400 ? "Bad Request" : "Not Found");
        std::ostringstream resp;
        resp << "HTTP/1.1 " << status << " " << st_text
             << "\r\nContent-Type: application/json\r\nContent-Length: " << json.size()
             << "\r\nConnection: close\r\n\r\n" << json;
        std::string r = resp.str();
        [[maybe_unused]] ssize_t s = ::send(cfd, r.data(), r.size(), MSG_NOSIGNAL);
        ::close(cfd);
    }
}

void IpcBridge::modem_watch_loop() {
    std::string last_state;
    while (!stop_.load()) {
        std::string r = query_unix_socket(modemd_sock(), "STATUS", 300);
        if (!r.empty() && r.find("RINGING") != std::string::npos && last_state != "RINGING") {
            last_state = "RINGING";
            std::string num;
            if (size_t p = r.find("NUMBER="); p != std::string::npos) {
                size_t end = r.find_first_of(" \r\n", p + 7);
                num = r.substr(p + 7, end - (p + 7));
            }
            if (on_incoming_call_) on_incoming_call_(num);
        } else if (r.find("RINGING") == std::string::npos) {
            last_state.clear();
        }
        ::sleep(1);
    }
}

}  // namespace ztos::w10m
