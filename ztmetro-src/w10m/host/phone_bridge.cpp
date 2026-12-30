#include "phone_bridge.hpp"

#include <dirent.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

namespace ztos::w10m {

namespace {

std::string read_trimmed(const std::string& path) {
    std::ifstream f(path);
    if (!f) return {};
    std::string s;
    std::getline(f, s);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

std::string run_capture(const char* cmd) {
    std::string out;
    FILE* p = ::popen(cmd, "r");
    if (!p) return out;
    char buf[512];
    while (std::fgets(buf, sizeof(buf), p)) out += buf;
    ::pclose(p);
    return out;
}

std::string detect_timezone() {
    if (const char* tz = std::getenv("TZ"); tz && *tz) return std::string(tz + (*tz == ':'));
    char link[256] = {};
    ssize_t n = ::readlink("/etc/localtime", link, sizeof(link) - 1);
    if (n > 0) {
        link[n] = '\0';
        if (const char* zi = std::strstr(link, "zoneinfo/")) return std::string(zi + 9);
    }
    return read_trimmed("/etc/timezone");
}

}  // namespace

PhoneBridge::~PhoneBridge() {
    stop();
}

void PhoneBridge::start(SocketClient* sock) {
    stop();
    sock_ = sock;
    stop_.store(false);
    th_ = std::thread(&PhoneBridge::loop, this);
}

void PhoneBridge::stop() {
    stop_.store(true);
    if (th_.joinable()) th_.join();
}

void PhoneBridge::force_sync_all() {
    last_batt_ = -999;
    last_tz_.clear();
    last_net_sig_.clear();
    poll_battery();
    poll_timezone();
    poll_network();
    poll_wifi();
    poll_ril();
}

void PhoneBridge::handle_wifi_action(const std::string& arg) {
    if (arg == "look") {
        wifi_scan_req_.store(true);
    } else if (arg == "panel") {
        // Headless host: Wi-Fi networks are managed via Sound+/Settings+ over localhost IPC.
        // Acknowledge immediately so W10M Settings does not hang waiting for Android panel.
        if (sock_) sock_->send_line("W back");
    }
}

void PhoneBridge::poll_battery() {
    if (!sock_) return;
    int pct = -1;
    bool plugged = false, charging = false;
    DIR* d = ::opendir("/sys/class/power_supply");
    if (d) {
        while (dirent* e = ::readdir(d)) {
            if (e->d_name[0] == '.') continue;
            std::string base = std::string("/sys/class/power_supply/") + e->d_name;
            std::string type = read_trimmed(base + "/type");
            if (type == "Battery") {
                std::string cap = read_trimmed(base + "/capacity");
                if (!cap.empty()) pct = std::clamp(std::atoi(cap.c_str()), 0, 100);
                std::string st = read_trimmed(base + "/status");
                if (st == "Charging" || st == "Full") charging = true;
            } else if (type == "USB" || type == "Mains" || type == "Wireless") {
                std::string on = read_trimmed(base + "/online");
                if (on == "1") plugged = true;
            }
        }
        ::closedir(d);
    }
    if (pct != last_batt_ || plugged != last_plugged_ || charging != last_charging_) {
        last_batt_ = pct;
        last_plugged_ = plugged;
        last_charging_ = charging;
        sock_->send_battery(pct, plugged || charging, charging);
    }
}

void PhoneBridge::poll_timezone() {
    if (!sock_) return;
    std::string tz = detect_timezone();
    if (!tz.empty() && tz != last_tz_) {
        last_tz_ = tz;
        sock_->send_timezone(tz);
    }
}

void PhoneBridge::poll_network() {
    if (!sock_) return;
    std::string out = run_capture("nmcli -t -f DEVICE,TYPE,STATE dev status 2>/dev/null");
    std::string kind = "none";
    std::string iface = "-";
    std::istringstream is(out);
    std::string line;
    while (std::getline(is, line)) {
        if (line.find(":connected") == std::string::npos) continue;
        size_t c1 = line.find(':');
        size_t c2 = line.find(':', c1 + 1);
        if (c1 == std::string::npos || c2 == std::string::npos) continue;
        std::string dev = line.substr(0, c1);
        std::string type = line.substr(c1 + 1, c2 - c1 - 1);
        if (type == "wifi") { kind = "wifi"; iface = dev; break; }
        if (type == "gsm" || type == "cdma") { kind = "mobile"; iface = dev; }
        else if (type == "ethernet" && kind == "none") { kind = "ethernet"; iface = dev; }
    }
    std::string sig = kind + "|" + iface;
    if (sig != last_net_sig_) {
        last_net_sig_ = sig;
        ++net_change_;
        sock_->send_network(kind, kind == "mobile", kind != "none", iface, net_change_);
    }
}

void PhoneBridge::poll_wifi() {
    if (!sock_) return;
    std::string radio = read_trimmed("/sys/class/ieee80211/phy0/rfkill0/state");
    bool on = (radio != "0");
    std::string nm_radio = run_capture("nmcli radio wifi 2>/dev/null");
    if (nm_radio.find("disabled") != std::string::npos) on = false;
    else if (nm_radio.find("enabled") != std::string::npos) on = true;

    std::vector<std::string> entries;
    if (on) {
        std::string scan = run_capture("nmcli -t -f IN-USE,SECURITY,SIGNAL,FREQ,SSID dev wifi list --rescan no 2>/dev/null");
        std::istringstream is(scan);
        std::string line;
        while (std::getline(is, line)) {
            if (entries.size() >= 20) break;
            // Format: IN-USE:SECURITY:SIGNAL:FREQ:SSID
            std::vector<std::string> parts;
            size_t pos = 0;
            for (int k = 0; k < 4; ++k) {
                size_t c = line.find(':', pos);
                if (c == std::string::npos) break;
                parts.push_back(line.substr(pos, c - pos));
                pos = c + 1;
            }
            if (parts.size() < 4) continue;
            std::string ssid = line.substr(pos);
            if (ssid.empty()) continue;
            int used = (parts[0] == "*") ? 1 : 0;
            int sec = parts[1].empty() ? 0 : (parts[1].find("802.1X") != std::string::npos ? 2 : 1);
            int sig_pct = std::clamp(std::atoi(parts[2].c_str()), 0, 100);
            int dbm = -100 + sig_pct / 2;
            int mhz = std::atoi(parts[3].c_str());
            if (mhz <= 0) mhz = 2412;
            std::ostringstream e;
            e << used << " " << sec << " " << dbm << " " << mhz << " " << hex_encode(ssid);
            entries.push_back(e.str());
        }
    }
    sock_->send_wifi_list(on, entries);
}

void PhoneBridge::poll_ril() {
    if (!sock_) return;
    int sim_present = 0, reg_state = 0, rssi_dbm = -113;
    std::string op_name, imei;

    // Query /run/ztos-modemd.sock if active (read-only status; IMEI kept strictly in RAM, never logged).
    std::string raw = run_capture("test -S /run/ztos-modemd.sock && printf 'STATUS\\n' | socat -t1 - UNIX-CONNECT:/run/ztos-modemd.sock 2>/dev/null || true");
    if (!raw.empty()) {
        std::istringstream is(raw);
        std::string line;
        while (std::getline(is, line)) {
            if (line.rfind("sim=", 0) == 0) sim_present = (line.find("1") != std::string::npos || line.find("ready") != std::string::npos) ? 1 : 0;
            else if (line.rfind("reg=", 0) == 0) reg_state = std::atoi(line.c_str() + 4);
            else if (line.rfind("rssi=", 0) == 0) rssi_dbm = std::atoi(line.c_str() + 5);
            else if (line.rfind("operator=", 0) == 0) op_name = line.substr(9);
            else if (line.rfind("imei=", 0) == 0) imei = line.substr(5);
        }
    }
    std::string sig = std::to_string(sim_present) + "|" + std::to_string(reg_state) + "|" +
                      std::to_string(rssi_dbm) + "|" + op_name + "|" + (imei.empty() ? "0" : "1");
    if (sig != last_ril_sig_) {
        last_ril_sig_ = sig;
        sock_->send_ril_status(sim_present, reg_state, rssi_dbm, op_name, imei);
    }
}

void PhoneBridge::loop() {
    int tick = 0;
    while (!stop_.load()) {
        if (tick % 5 == 0) {
            poll_battery();
            poll_timezone();
            poll_network();
        }
        if (tick % 10 == 0) {
            poll_ril();
        }
        if (wifi_scan_req_.exchange(false) || tick % 15 == 0) {
            poll_wifi();
        }
        ++tick;
        ::sleep(1);
    }
}

}  // namespace ztos::w10m
