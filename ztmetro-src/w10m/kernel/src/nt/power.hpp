// The kernel's power manager (power.cpp).
#pragma once
#include "../nt.hpp"

namespace pn {

// When the states of wnf.cpp are there. The session's first process does it.
void power_init();
// The phone's battery, for the session's host. Below 0 percent: there is none.
void power_battery(i32 percent, bool plugged, bool charging);
// Initial / host-synced display brightness percent (1..100).
void power_brightness(i32 percent);
// Screen power state from host (updates DisplayState, MonitorOn, SessionDisplay WNF).
void power_display_state(bool on);
// What the Power service sends to \PowerPort.
void power_message(u64 data, u32 size);

}  // namespace pn
