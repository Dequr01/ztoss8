// What Android tells of the phone, by lines from the app (win32k/host.cpp). The battery is in nt/power.cpp.
//
//   B <percent> <plugged 0|1> <charging 0|1>    the battery; -1 percent: there is none
//   N <kind> <metered 0|1> <validated 0|1> <interface or -> <change>    the network; any other line than the last one means
//                                               that addresses may have changed, too
//   W <on 0|1> {<used 0|1> <security> <dBm> <MHz> <name>}...    Wi-Fi: the networks around, and which of them Android uses.
//                                               Security: 0 none, 1 a password, 2 accounts; the name in hexadecimal digits
//   W back                                      Android's panel of networks (W panel, host.cpp) is closed, or was not opened
//   Z <place>                                   the time zone, as Europe/Berlin; again when the clock was set
#pragma once
#include <string>

#include "win32k/session.hpp"

namespace pn {

// The session's; the user lock guards the texts.
struct Phone {
    win32k::ShmEvent changed;       // one of those below
    std::atomic<u32> network{0}, zone{0};  // how often there was news
    std::atomic<u32> neighbours{0};  // how often a process saw the gateway's hardware address for the first time (nt/nsi.cpp)
    std::atomic<u32> v6_silent{0};   // `network` + 1 if IPv6 gives no answer in that one (nt/addrsort.cpp)
    std::atomic<u32> zone_told{0};  // the news of the zone that a process has told Windows' programs
    char network_line[128] = {}, place[64] = {};
    // In-memory RIL state from host modem bridge (never written to logs or files).
    std::atomic<i32> sim_present{0};
    std::atomic<i32> reg_state{0};
    std::atomic<i32> rssi_dbm{-113};
    char operator_name[64] = {};
    char imei[32] = {};
};
inline Phone& phone() { return win32k::shared_state<Phone>(win32k::SLOT_PHONE); }

// For the session's host. False: not such a line.
bool phone_line(const std::string& line);

}  // namespace pn
