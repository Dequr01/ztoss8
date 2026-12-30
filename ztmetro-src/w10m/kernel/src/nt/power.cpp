// The kernel's power manager, as far as programs ask it something. Android decides when the phone sleeps; from there comes
// how full the battery is, too (phone.hpp).
//
// Power settings are what programs register for with PowerSettingRegisterNotification: a GUID and a value, one for the time
// at the charger and one for the time without. Some are the kernel's own (the battery's percentage, whether the screen is
// on), the others are those of the power scheme, which the Power service sends to \PowerPort. Each has a WNF state, whose
// name powrprof.dll gets by question 0x3A. The state holds nothing: whoever is told asks by 0x3B for the value. A setting
// that nobody has set yet has no name; there is one more state for the news that settings were added.
//
// The numbers, sizes and answers are those of NtPowerInformation in ntoskrnl.exe 15254.
#include "power.hpp"

#include <utility>
#include <algorithm>
#include <cstring>

#include "../ke.hpp"
#include "../log.hpp"
#include "../object.hpp"
#include "../syscall.hpp"
#include "../win32k/host.hpp"
#include "ttm.hpp"

namespace pn {

using namespace win32k;

namespace {

struct Guid {
    u32 a;
    u16 b, c;
    u8 d[8];
    bool operator==(const Guid& o) const { return std::memcmp(this, &o, sizeof o) == 0; }
};
constexpr Guid kNone{};
constexpr Guid kPowerSource{0x5D3E9A59, 0xE9D5, 0x4B00, {0xA6, 0xBD, 0xFF, 0x34, 0xFF, 0x51, 0x65, 0x48}};     // 0 the charger, 1 the battery
constexpr Guid kBatteryPercent{0xA7AD8041, 0xB45A, 0x4CAE, {0x87, 0xA3, 0xEE, 0xCB, 0xB4, 0x68, 0xA9, 0xE1}};
constexpr Guid kBatteryCount{0x7D263F15, 0xFCA4, 0x49E5, {0x85, 0x4B, 0xA9, 0xF2, 0xBF, 0xBD, 0x5C, 0x24}};
constexpr Guid kDisplayState{0x6FE69556, 0x704A, 0x47A0, {0x8F, 0x24, 0xC2, 0x8D, 0x93, 0x6F, 0xDA, 0x47}};    // 1 on
constexpr Guid kMonitorOn{0x02731015, 0x4510, 0x4526, {0x99, 0xE6, 0xE5, 0xA1, 0x7E, 0xBD, 0x1A, 0xEA}};
constexpr Guid kSessionDisplay{0x2B84C20E, 0xAD23, 0x4DDF, {0x93, 0xDB, 0x05, 0xFF, 0xBD, 0x7E, 0xFC, 0xA5}};
constexpr Guid kSessionUser{0x3C0F4548, 0xC03F, 0x4C4D, {0xB9, 0xF2, 0x23, 0x7E, 0xDE, 0x68, 0x63, 0x76}};     // 0 somebody is there
constexpr Guid kGlobalUser{0x786E8A1D, 0xB427, 0x4344, {0x92, 0x07, 0x09, 0xE7, 0x0B, 0xDC, 0xBE, 0xA9}};
constexpr Guid kLowPower{0xE1233993, 0xEAA4, 0x470F, {0x9D, 0xE7, 0xA3, 0x51, 0xC1, 0xB6, 0xFB, 0x71}};       // 1 the phone sleeps with the network on
constexpr Guid kSaverStatus{0xE00958C0, 0xC213, 0x4ACE, {0xAC, 0x77, 0xFE, 0xCC, 0xED, 0x2E, 0xEE, 0xA5}};     // 1 the battery saver is on
constexpr Guid kVideoBrightness{0xADED5E82, 0xB909, 0x4619, {0x99, 0x49, 0xF5, 0xD7, 0x1D, 0xAC, 0x0B, 0xCB}};  // 0..100%
constexpr u64 kSaverState = 0x41C6013DA3BC2075ull;  // WNF_PO_ENERGY_SAVER_STATE

struct Value {
    u32 stamp = 0;  // another number with every change, by which powrprof.dll knows what it has seen
    svector<u8> data;
};
struct Setting {
    Guid id;
    u64 name = 0;  // of its WNF state, 0 while nobody asked
    Value at[2];   // with the charger, without
};
struct Power {
    bool ready = false;
    svector<Setting> settings;
    u32 stamp = 0;
    u64 added = 0;  // the state that says that there are new settings
    i32 percent = -1;
    bool plugged = true, charging = false;
};

Power& power() { return shared_state<Power>(SLOT_POWER); }  // the ke lock guards it; call before taking that

std::string text(const Guid& g) {
    char b[40];
    std::snprintf(b, sizeof b, "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", g.a, g.b, g.c, g.d[0], g.d[1], g.d[2], g.d[3], g.d[4],
                  g.d[5], g.d[6], g.d[7]);
    return b;
}

Setting* find(Power& p, const Guid& id) {
    auto it = std::find_if(p.settings.begin(), p.settings.end(), [&](const Setting& s) { return s.id == id; });
    return it == p.settings.end() ? nullptr : &*it;
}

// The value for the charger (0), without it (1), or both (2).
void set(const Guid& id, u32 where, const void* data, u32 size) {
    u64 tell[2] = {};
    {
        Power& p = power();
        ke::Guard g;
        Setting* s = find(p, id);
        if (!s) {
            p.settings.push_back({id, 0, {}});
            s = &p.settings.back();
            tell[0] = p.added;
        }
        for (u32 i = 0; i < 2; ++i) {
            Value& v = s->at[i];
            if ((where != 2 && where != i) || (v.stamp && v.data.size() == size && std::memcmp(v.data.data(), data, size) == 0)) continue;
            v.data.assign(static_cast<const u8*>(data), static_cast<const u8*>(data) + size);
            v.stamp = ++p.stamp;
            tell[1] = s->name;
        }
    }
    for (u64 name : tell)
        if (name) publish_wnf(name, nullptr, 0, nullptr);
}
void set(const Guid& id, u32 value) { set(id, 2, &value, 4); }

// Question 0x3A: the state's name.
NTSTATUS setting_name(const Guid* id, u64& name) {
    Power& p = power();
    bool fresh = false;
    {
        ke::Guard g;
        Setting* s = id ? find(p, *id) : nullptr;
        if (id && !s) {
            PN_REFUSED("[power] nobody has set %s yet", text(*id).c_str());
            return st::NOT_FOUND;
        }
        u64& have = id ? s->name : p.added;
        if (!have) have = temporary_wnf_name(), fresh = id;
        name = have;
    }
    if (fresh) publish_wnf(name, nullptr, 0, nullptr);  // so that the first one hears the value there is
    return st::SUCCESS;
}

// Question 0x3B: {the size of what follows, three times {stamp, size, data}}: with the charger, without, and with neither.
// Where the electricity comes from does not depend on that.
NTSTATUS setting_value(const Guid& id, u64 out, u32 room) {
    Power& p = power();
    ke::Guard g;
    const Setting* s = find(p, id);
    if (!s) return st::NOT_FOUND;
    std::vector<u8> all;
    for (u32 i = 0; i < 3; ++i) {
        const Value& v = s->at[id == kPowerSource ? !p.plugged : i > 0];
        const u32 head[2] = {v.stamp, static_cast<u32>(v.data.size())};
        all.insert(all.end(), reinterpret_cast<const u8*>(head), reinterpret_cast<const u8*>(head + 2));
        all.insert(all.end(), v.data.begin(), v.data.end());
    }
    if (room < 4 + all.size()) return st::BUFFER_TOO_SMALL;
    *gp<u32>(out) = static_cast<u32>(all.size());
    std::memcpy(gp<void>(out + 4), all.data(), all.size());
    return st::SUCCESS;
}

struct BatteryState {  // SYSTEM_BATTERY_STATE
    u8 plugged, present, charging, discharging, spare[4];
    u32 capacity, remaining, rate, seconds, alert[2];
};
static_assert(sizeof(BatteryState) == 0x20);
constexpr u32 kCapacity = 10000;  // Android tells the percentage only; as many mWh as a phone's has, about
constexpr u32 kUnknownRate = 0x80000000, kUnknownTime = ~0u;

BatteryState battery() {
    Power& p = power();
    ke::Guard g;
    BatteryState b{};
    b.plugged = p.plugged;
    b.seconds = kUnknownTime;
    if (p.percent < 0) return b;
    b.present = 1;
    b.charging = p.charging;
    b.discharging = !p.plugged;
    b.capacity = kCapacity;
    b.remaining = kCapacity / 100 * static_cast<u32>(p.percent);
    b.rate = kUnknownRate;
    return b;
}

struct Capabilities {  // SYSTEM_POWER_CAPABILITIES
    u8 power_button, sleep_button, lid, s1, s2, s3, s4, s5, hibernation_file, full_wake, dims, apm, ups, thermal, throttle;
    u8 throttle_least, throttle_most, fast_s4, hiberboot, wake_alarm, always_on, disks_stop, hibernation_type, network_in_standby;
    u8 spare[6], batteries, batteries_short;
    u32 scale[6], wake[5];
};
static_assert(sizeof(Capabilities) == 0x4C);

Capabilities capabilities() {
    Capabilities c{};
    c.power_button = c.s5 = c.dims = 1;
    c.always_on = 1;  // as every phone: it goes on working with the screen off, instead of a sleep of the processor
    c.throttle_most = 100;
    c.batteries = battery().present;
    return c;
}

}  // namespace

void power_init() {
    {
        Power& p = power();
        ke::Guard g;
        if (std::exchange(p.ready, true)) return;
    }
    const u32 on = 0, off = 1;
    set(kPowerSource, 0, &on, 4);
    set(kPowerSource, 1, &off, 4);
    for (const Guid& id : {kDisplayState, kMonitorOn, kSessionDisplay}) set(id, 1);
    for (const Guid& id : {kSessionUser, kGlobalUser, kLowPower, kSaverStatus}) set(id, 0);
    const u32 saver[2] = {1, ~0u};  // it could save (1), and does not (2)
    publish_wnf(kSaverState, saver, sizeof saver, nullptr);
    set(kBatteryCount, battery().present);
}

void power_battery(i32 percent, bool plugged, bool charging) {
    u64 source = 0;
    {
        Power& p = power();
        ke::Guard g;
        const bool other = p.plugged != plugged;
        p.percent = std::clamp(percent, -1, 100);
        p.plugged = plugged;
        p.charging = charging;
        if (const Setting* s = find(p, kPowerSource); s && other) source = s->name;
    }
    PN_INFO("[power] battery %d%%, plugged in %d, charging %d", percent, plugged, charging);
    set(kBatteryCount, percent >= 0);
    if (percent >= 0) set(kBatteryPercent, static_cast<u32>(std::min(percent, 100)));
    if (source) publish_wnf(source, nullptr, 0, nullptr);
}

void power_brightness(i32 percent) {
    u32 clamped = static_cast<u32>(std::clamp(percent, 1, 100));
    set(kVideoBrightness, clamped);
}

void power_display_state(bool on) {
    const u32 v = on ? 1u : 0u;
    for (const Guid& id : {kDisplayState, kMonitorOn, kSessionDisplay}) set(id, v);
    PN_INFO("[power] display state -> %s", on ? "on" : "off");
}

// {what, ?, ?, GUID of the profile, of the setting, of its group, 0 with the charger or 1 without, size, value} for what = 4,
// a value of the power scheme. Profiles have settings of their own for a while; we have none of these.
void power_message(u64 data, u32 size) {
    const u32 what = size >= 4 ? *gp<u32>(data) : 0;
    if (what != 4 || size < 0x44) {
        PN_REFUSED("[power] message %u of %u bytes is not implemented", what, size);
        return;
    }
    const u32 n = std::min(*gp<u32>(data + 0x40), size - 0x44);
    const Guid id = *gp<Guid>(data + 0x1C);
    if (*gp<Guid>(data + 0x0C) == kNone) {
        set(id, *gp<u32>(data + 0x3C) != 0, gp<void>(data + 0x44), n);
        if (id == kVideoBrightness && n >= 4) {
            u32 pct = std::clamp(*gp<u32>(data + 0x44), 1u, 100u);
            win32k::tell_display("Y " + std::to_string(pct));
        }
    }
}

// NtPowerInformation(Level, In, InLength, Out, OutLength)
NTSYS(NtPowerInformation) {
    const u32 level = c.arg32(0), in_len = c.arg(1) ? c.arg32(2) : 0, len = c.arg(3) ? c.arg32(4) : 0;
    const u64 in = in_len ? c.arg(1) : 0, out = c.arg(3);
    PN_TRACE("    power level 0x%x, %u bytes in, %u out", level, in_len, len);
    auto answer = [&](const auto& a) {
        if (in || !len) return st::INVALID_PARAMETER;
        if (len < sizeof a) return st::BUFFER_TOO_SMALL;
        std::memcpy(gp<void>(out), &a, sizeof a);
        return st::SUCCESS;
    };
    switch (level) {
        case 0x04: return answer(capabilities());
        case 0x05: return answer(battery());
        case 0x0C: {  // SystemPowerInformation {idleness at which it would sleep, idleness, seconds until then, cooling}
            const u32 a[4] = {0, 0, 0, 2};  // it does not count them; no fan and no thermal zone
            return answer(a);
        }
        case 0x0E: case 0x0F: return answer(u64{0});  // when it last woke up and slept: it never did
        case 0x10: return answer(u32{0});             // what programs keep it awake for
        case 0x1C: case 0x1D: case 0x23:              // marks in a trace
        case 0x25:                                    // the Power service knows of the shutdown
            return st::SUCCESS;
        // To keep the phone or a process awake: a handle, and what it is to do from now on. Android decides this.
        case 0x2B:
            if (!in || len < 8) return st::INVALID_PARAMETER;
            *gp<u64>(out) = handles().insert(std::make_shared<Event>(true, false), 0x1F0003);
            return st::SUCCESS;
        case 0x2C: return st::SUCCESS;
        case 0x3A:
            if (!len || (in && in_len != 0x14)) return st::INVALID_PARAMETER;  // {GUID, session}
            return len < 8 ? st::BUFFER_TOO_SMALL : setting_name(in ? gp<Guid>(in) : nullptr, *gp<u64>(out));
        case 0x3B: return in_len != 0x10 || len < 4 ? st::INVALID_PARAMETER : setting_value(*gp<Guid>(in), out, len);
        case 0x41: return answer(u8{0});  // fast startup is on
        case 0x42: return answer(capabilities().always_on);
        case 0x4B: return answer(u32{8});  // PlatformRoleSlate, which phones say too
        case kPowerInternal:
            return in_len < 4 ? st::INVALID_PARAMETER : power_internal(*gp<u32>(in), in, in_len, out, len);
    }
    PN_REFUSED("[power] question 0x%x is not supported (%u bytes in, %u out)", level, in_len, len);
    return st::NOT_SUPPORTED;
}

}  // namespace pn
