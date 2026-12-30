#include "protocol.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <sstream>

namespace ztos::w10m {

std::string hex_encode(const std::string& s) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        out.push_back(kHex[c >> 4]);
        out.push_back(kHex[c & 0xF]);
    }
    return out;
}

std::string escape_clipboard(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') continue;
        else out.push_back(c);
    }
    return out;
}

bool parse_server_line(const std::string& line, int attached_fd, const HostCallbacks& cb) {
    if (line.empty()) return false;
    const char cmd = line[0];
    switch (cmd) {
    case 'f': {
        int w = 0, h = 0, stride = 0, offset = 0;
        if (std::sscanf(line.c_str(), "f %d %d %d %d", &w, &h, &stride, &offset) == 4) {
            if (cb.on_frame_shm) cb.on_frame_shm(w, h, stride, offset, attached_fd);
            return true;
        }
        return false;
    }
    case 'd': {
        DirtyRect r;
        if (std::sscanf(line.c_str(), "d %d %d %d %d", &r.x, &r.y, &r.w, &r.h) == 4) {
            if (cb.on_dirty) cb.on_dirty(r);
            return true;
        }
        return false;
    }
    case 'a': {
        if (line == "a +") {
            if (cb.on_volume_louder) cb.on_volume_louder();
            return true;
        }
        int playing = 0;
        if (std::sscanf(line.c_str(), "a %d", &playing) == 1) {
            if (cb.on_audio_out) cb.on_audio_out(playing != 0, attached_fd);
            return true;
        }
        return false;
    }
    case 'R': {
        int rec = 0;
        if (std::sscanf(line.c_str(), "R %d", &rec) == 1) {
            if (cb.on_audio_in) cb.on_audio_in(rec != 0, attached_fd);
            return true;
        }
        return false;
    }
    case 'V': {
        int strength = 0;
        if (std::sscanf(line.c_str(), "V %d", &strength) == 1) {
            if (cb.on_vibrate) cb.on_vibrate(strength);
            return true;
        }
        return false;
    }
    case 'Y': {
        int pct = 0;
        if (std::sscanf(line.c_str(), "Y %d", &pct) == 1) {
            if (cb.on_brightness) cb.on_brightness(pct);
            return true;
        }
        return false;
    }
    case 't': {
        int light = 0;
        unsigned accent = 0;
        if (std::sscanf(line.c_str(), "t %d %u", &light, &accent) == 2) {
            if (cb.on_theme) cb.on_theme(light != 0, accent);
            return true;
        }
        return false;
    }
    case 'c': {
        CameraReq req;
        if (line == "c ask") {
            req.ask_permission = true;
            if (cb.on_camera) cb.on_camera(req, attached_fd);
            return true;
        }
        unsigned s = 0, f = 0, w = 0, h = 0, fps = 30;
        int n = std::sscanf(line.c_str(), "c %u %u %u %u %u", &s, &f, &w, &h, &fps);
        if (n >= 1) {
            req.stream = s;
            req.facing = f;
            req.width = w;
            req.height = h;
            req.fps = fps ? fps : 30;
            if (cb.on_camera) cb.on_camera(req, attached_fd);
            return true;
        }
        return false;
    }
    case 's': {
        if (line.size() < 3) return false;
        std::string rest = line.substr(2);
        size_t sp = rest.find(' ');
        std::string verb = (sp == std::string::npos) ? rest : rest.substr(0, sp);
        std::string arg = (sp == std::string::npos) ? std::string() : rest.substr(sp + 1);
        if (cb.on_shell_action) cb.on_shell_action(verb, arg);
        return true;
    }
    case 'x': {
        int restart = 0;
        std::sscanf(line.c_str(), "x %d", &restart);
        if (cb.on_exit) cb.on_exit(restart != 0);
        return true;
    }
    default:
        return false;
    }
}

SocketClient::~SocketClient() {
    close();
    delete static_cast<std::mutex*>(mu_);
}

bool SocketClient::connect_session(const std::string& session_name, int timeout_ms) {
    if (!mu_) mu_ = new std::mutex();
    close();
    stop_.store(false);

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (session_name.size() + 1 >= sizeof(addr.sun_path)) return false;
    addr.sun_path[0] = '\0';  // abstract Unix namespace
    std::memcpy(addr.sun_path + 1, session_name.data(), session_name.size());
    const socklen_t len = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + session_name.size());

    int waited = 0;
    while (!stop_.load() && waited <= timeout_ms) {
        int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) return false;
        if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), len) == 0) {
            fd_ = fd;
            return true;
        }
        ::close(fd);
        ::usleep(100000);
        waited += 100;
    }
    return false;
}

void SocketClient::close() {
    if (fd_ >= 0) {
        ::shutdown(fd_, SHUT_RDWR);
        ::close(fd_);
        fd_ = -1;
    }
}

void SocketClient::stop() {
    stop_.store(true);
    if (fd_ >= 0) ::shutdown(fd_, SHUT_RD);
}

void SocketClient::run_loop(const HostCallbacks& cb) {
    std::string buf;
    std::vector<int> pending_fds;
    char chunk[4096];
    alignas(cmsghdr) char cbuf[CMSG_SPACE(sizeof(int) * 8)];

    while (!stop_.load() && fd_ >= 0) {
        pollfd pfd{fd_, POLLIN, 0};
        int pr = ::poll(&pfd, 1, 200);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) continue;

        iovec iov{chunk, sizeof(chunk)};
        msghdr msg{};
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = cbuf;
        msg.msg_controllen = sizeof(cbuf);

        ssize_t n = ::recvmsg(fd_, &msg, 0);
        if (n <= 0) {
            if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            break;
        }

        for (cmsghdr* c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                const size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                const int* fds = reinterpret_cast<const int*>(CMSG_DATA(c));
                for (size_t i = 0; i < count; ++i) pending_fds.push_back(fds[i]);
            }
        }

        buf.append(chunk, static_cast<size_t>(n));
        size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos) {
            std::string line = buf.substr(0, nl);
            buf.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();

            int attached_fd = -1;
            const bool expects_fd =
                (!line.empty() && line[0] == 'f') ||
                line == "a 1" ||
                line == "R 1" ||
                (!line.empty() && line[0] == 'c' && line != "c ask" && line.rfind("c 0", 0) != 0);
            if (expects_fd && !pending_fds.empty()) {
                attached_fd = pending_fds.front();
                pending_fds.erase(pending_fds.begin());
            }
            if (!parse_server_line(line, attached_fd, cb) && attached_fd >= 0) {
                ::close(attached_fd);
            }
        }
    }
    for (int fd : pending_fds) ::close(fd);
}

bool SocketClient::send_line(const std::string& line) {
    if (!mu_) return false;
    std::lock_guard<std::mutex> lk(*static_cast<std::mutex*>(mu_));
    if (fd_ < 0) return false;
    std::string data = line + "\n";
    size_t sent = 0;
    while (sent < data.size()) {
        ssize_t n = ::send(fd_, data.data() + sent, data.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        sent += static_cast<size_t>(n);
    }
    return true;
}

bool SocketClient::send_size(int w, int h) {
    char b[64];
    std::snprintf(b, sizeof(b), "z %d %d", w, h);
    return send_line(b);
}

std::string format_touch_frame(uint64_t ms, const std::vector<TouchPoint>& pts) {
    const size_t count = pts.size() > 10 ? 10 : pts.size();
    std::ostringstream os;
    os << "T " << ms << " " << count;
    for (size_t i = 0; i < count; ++i) {
        const auto& p = pts[i];
        char st = (p.state == 'd' || p.state == 'm' || p.state == 'u' || p.state == 'c') ? p.state : 'u';
        os << " " << p.id << " " << st << " " << p.x << " " << p.y;
    }
    return os.str();
}

bool SocketClient::send_touch_frame(uint64_t ms, const std::vector<TouchPoint>& pts) {
    return send_line(format_touch_frame(ms, pts));
}

bool SocketClient::send_pointer(int x, int y, uint32_t buttons) {
    char b[64];
    std::snprintf(b, sizeof(b), "m %d %d %u", x, y, buttons);
    return send_line(b);
}

bool SocketClient::send_key(uint32_t vk, bool down) {
    char b[48];
    std::snprintf(b, sizeof(b), "k %u %u", vk, down ? 1u : 0u);
    return send_line(b);
}

bool SocketClient::send_power(bool down) {
    return send_line(down ? "P 1" : "P 0");
}

bool SocketClient::send_display_state(bool on) {
    return send_line(on ? "D 1" : "D 0");
}

bool SocketClient::send_lock_pulse() {
    return send_line("L 1");
}

bool SocketClient::send_battery(int percent, bool plugged, bool charging) {
    char b[64];
    std::snprintf(b, sizeof(b), "B %d %d %d", percent, plugged ? 1 : 0, charging ? 1 : 0);
    return send_line(b);
}

bool SocketClient::send_brightness(int percent) {
    char b[32];
    std::snprintf(b, sizeof(b), "Y %d", percent);
    return send_line(b);
}

bool SocketClient::send_ril_status(int sim_present, int reg_state, int rssi_dbm,
                                   const std::string& op_name, const std::string& imei) {
    std::ostringstream os;
    os << "I " << (sim_present ? 1 : 0) << " " << reg_state << " " << rssi_dbm
       << " " << (op_name.empty() ? "-" : hex_encode(op_name))
       << " " << (imei.empty() ? "-" : hex_encode(imei));
    return send_line(os.str());
}

bool SocketClient::send_timezone(const std::string& iana_tz) {
    return send_line("Z " + iana_tz);
}

bool SocketClient::send_network(const std::string& kind, bool metered, bool validated,
                                const std::string& iface, uint32_t change) {
    std::ostringstream os;
    os << "N " << kind << " " << (metered ? 1 : 0) << " " << (validated ? 1 : 0)
       << " " << (iface.empty() ? "-" : iface) << " " << change;
    return send_line(os.str());
}

bool SocketClient::send_wifi_list(bool on, const std::vector<std::string>& encoded_entries) {
    std::ostringstream os;
    os << "W " << (on ? 1 : 0);
    for (const auto& e : encoded_entries) os << " " << e;
    return send_line(os.str());
}

bool SocketClient::send_camera_caps(const std::string& line) {
    return send_line(line);
}

bool SocketClient::send_camera_state(uint32_t stream, uint32_t state) {
    char b[48];
    std::snprintf(b, sizeof(b), "S %u %u", stream, state);
    return send_line(b);
}

bool SocketClient::send_camera_perm(int state) {
    char b[32];
    std::snprintf(b, sizeof(b), "Q %d", state);
    return send_line(b);
}

bool SocketClient::send_orientation(int degrees) {
    char b[32];
    std::snprintf(b, sizeof(b), "O %d", degrees);
    return send_line(b);
}

bool SocketClient::send_launch(const std::string& program, const std::vector<std::string>& args) {
    std::string line = "r\t" + program;
    for (const auto& a : args) {
        line.push_back('\t');
        line += a;
    }
    return send_line(line);
}

bool SocketClient::send_shutdown() {
    return send_line("X");
}

}  // namespace ztos::w10m
