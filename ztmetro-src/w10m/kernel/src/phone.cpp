#include "phone.hpp"

#include <cstdio>
#include <cstring>

#include "log.hpp"
#include "nt/power.hpp"
#include "nt/wifi.hpp"

namespace pn {

namespace {
std::string hex_decode(const char* hex) {
    if (!hex || std::strcmp(hex, "-") == 0) return {};
    auto val = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return -1;
    };
    std::string out;
    for (size_t i = 0; hex[i] && hex[i + 1]; i += 2) {
        int hi = val(hex[i]), lo = val(hex[i + 1]);
        if (hi < 0 || lo < 0) break;
        out.push_back(static_cast<char>((hi << 4) | lo));
    }
    return out;
}
}  // namespace

bool phone_line(const std::string& line) {
    if (line.size() < 2 || line[1] != ' ') return false;
    const char* text = line.c_str() + 2;
    Phone& p = phone();
    switch (line[0]) {
        case 'B': {
            i32 percent, plugged, charging;
            if (std::sscanf(text, "%d %d %d", &percent, &plugged, &charging) == 3) power_battery(percent, plugged, charging);
            return true;
        }
        case 'Y': {
            i32 pct = 0;
            if (std::sscanf(text, "%d", &pct) == 1) power_brightness(pct);
            return true;
        }
        case 'D': {
            i32 on = 1;
            if (std::sscanf(text, "%d", &on) == 1) power_display_state(on != 0);
            return true;
        }
        case 'I': {
            i32 sim = 0, reg = 0, rssi = -113;
            char op_hex[160] = {}, imei_hex[80] = {};
            if (std::sscanf(text, "%d %d %d %159s %79s", &sim, &reg, &rssi, op_hex, imei_hex) >= 3) {
                std::string op = hex_decode(op_hex);
                std::string im = hex_decode(imei_hex);
                win32k::UserGuard g;
                p.sim_present.store(sim ? 1 : 0, std::memory_order_relaxed);
                p.reg_state.store(reg, std::memory_order_relaxed);
                p.rssi_dbm.store(rssi, std::memory_order_relaxed);
                std::snprintf(p.operator_name, sizeof(p.operator_name), "%s", op.c_str());
                std::snprintf(p.imei, sizeof(p.imei), "%s", im.c_str());
                // Never log IMEI.
                PN_INFO("[phone] ril sim=%d reg=%d rssi=%d", sim ? 1 : 0, reg, rssi);
                p.changed.notify_all();
            }
            return true;
        }
        case 'N': {
            win32k::UserGuard g;
            if (line.size() - 2 >= sizeof p.network_line || std::strcmp(p.network_line, text) == 0) return true;
            wifi_new_network(p.network_line, text);
            std::strcpy(p.network_line, text);
            ++p.network;
            break;
        }
        case 'Z': {
            win32k::UserGuard g;
            if (line.size() - 2 >= sizeof p.place) return true;
            std::strcpy(p.place, text);
            ++p.zone;
            break;
        }
        case 'W':  // it logs what may be said of it
            if (wifi_line(text)) p.changed.notify_all();
            return true;
        default: return false;
    }
    PN_INFO("[phone] %s", line.c_str());
    p.changed.notify_all();
    return true;
}

}  // namespace pn
