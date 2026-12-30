// The graphics kernel's calls (D3DKMT* in gdi32, as the Windows driver kit's d3dkmthk.h has them).
// There is always the software adapter Windows calls the Microsoft Basic Render Driver: its
// user-mode half, d3d10warp.dll, draws with the CPU, so what is left for the kernel is
// bookkeeping of memory and synchronization. The phone's GPU is a second one (gpu.cpp).
#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "../boot.hpp"
#include "../dcomp/driver.hpp"
#include "../fs.hpp"
#include "../log.hpp"
#include "../spawn.hpp"
#include "../syscall.hpp"
#include "../vm.hpp"
#include "../wow/wow.hpp"
#include "dcomp.hpp"
#include "dxgk.hpp"
#include "gpu.hpp"
#include "host.hpp"
#include "draw.hpp"
#include "internal.hpp"
#include "panel.hpp"
#include "win32k.hpp"
#include "window.hpp"

namespace pn::win32k {

namespace {

// What a context gets to write its commands to: bytes, allocations (8 bytes each), patches (24).
constexpr u32 kCommands = 0x10000, kAllocations = 0x1000, kPatches = 0x1000;
constexpr u32 kBuffers = kCommands + kAllocations * 8 + kPatches * 24;

// The software adapter, and the phone's GPU, whose user-mode half is driver/umd (pntd3d.dll).
constexpr u32 kAdapter = 0x40000040, kGpu = ::gpu::kGpuAdapter;
constexpr u32 kLuidLow = 0x9A5E, kGpuLuidLow = 0x9A5F, kLuidHigh = 0;

// D3DKMT_ADAPTERINFO {hAdapter, LUID, NumOfSources, bPrecisePresentRegionsPreferred}
constexpr u32 kAdapterInfo[2][5] = {{kGpu, kGpuLuidLow, kLuidHigh, 1, 0}, {kAdapter, kLuidLow, kLuidHigh, 0, 0}};

bool have_gpu() {
    static const bool yes = [] {
        const char* v = std::getenv("POCKETNT_GPU");  // 0: do without it
        if ((v && *v == '0') || (!v && windows_mobile()) || !gpu_available()) return false;
        ResolvedPath rp;
        const std::u16string dll = wow::active() ? u"\\??\\C:\\Windows\\SysArm32\\pntd3d.dll"
                                                 : u"\\??\\C:\\Windows\\System32\\pntd3d.dll";
        return nt_success(resolve_nt_path(dll, rp)) && rp.exists;  // and the driver
    }();
    return yes;
}
// Two adapters on the desktop. The phone's programs know one only, the one with the display, and take whatever driver
// the kernel names for it: the GPU's for the few programs that draw much, WARP for all others and for dwm.exe. What they
// share has WARP's layout (make_shared in driver/umd).
bool two_adapters() { return !windows_mobile() && have_gpu(); }
bool chosen_for_gpu() {
    static const bool yes = [] {
        if (!have_gpu()) return false;
        std::string all = std::getenv("POCKETNT_GPU"), me = narrow(process().image_path.substr(process().image_path.rfind(u'\\') + 1));
        if (all == "1") return is_start();
        if (strcasecmp(all.c_str(), "apps") == 0) return true;
        all = "," + all + ",", me = "," + me + ",";
        return strcasestr(all.c_str(), me.c_str()) != nullptr;
    }();
    return yes;
}
bool on_gpu(u32 adapter) {
    if (two_adapters()) return adapter == kGpu;
    if (adapter != kAdapter || !windows_mobile()) return false;
    if (chosen_for_gpu() && gpu_fit()) return true;
    if (is_start()) {
        const char* v = std::getenv("POCKETNT_GPU");
        start_uses_warp(!v || *v == '0'    ? "the GPU driver is switched off"
                        : !gpu_available() ? "the app has no pntgpu"
                        : !have_gpu()      ? "the drive has no pntd3d.dll"
                        : !chosen_for_gpu() ? "POCKETNT_GPU names other programs"
                                            : nullptr);
    }
    return false;
}
// The adapter the display is on.
u32 display_luid() { return two_adapters() ? kGpuLuidLow : kLuidLow; }
bool is_luid(const u32* luid) { return luid[1] == kLuidHigh && (luid[0] == kLuidLow || (luid[0] == kGpuLuidLow && two_adapters())); }
const char16_t* adapter_name(bool gpu) { return gpu ? u"PocketNT Graphics (Vulkan)" : u"Microsoft Basic Render Driver"; }
// {vendor, device}
constexpr u32 kIds[2][2] = {{0x1414, 0x8C}, {0x1010, 0x4E54}};

void put(u64 at, std::u16string_view v) {
    std::memcpy(gp<void>(at), v.data(), v.size() * 2);
    *gp<u16>(at + v.size() * 2) = 0;
}

NTSTATUS list_adapters(u64 count_at, u64 list) {
    u32& n = *gp<u32>(count_at);
    u32 all = two_adapters() ? 2 : 1;
    if (list) {
        if (n < all) return st::BUFFER_TOO_SMALL;
        std::memcpy(gp<void>(list), kAdapterInfo[2 - all], all * sizeof kAdapterInfo[0]);
        if (all == 1 && windows_mobile()) gp<u32>(list)[3] = 1;  // the window manager needs an adapter with the display
    }
    n = all;
    return st::SUCCESS;
}

}  // namespace

namespace dxgk {
Object::~Object() {
    u64 whole = 0;
    if (owned) AddressSpace::get().free(memory, whole, MEM_RELEASE);
    if (view) AddressSpace::get().unmap_view(view);
}
u64 Object::seen() {
    if (!wow::active() || !in_session(memory)) return memory;
    static std::mutex mu;
    std::lock_guard lk(mu);
    const u64 from = align_down(memory, kPage);
    if (!view) {
        const u64 all = align_up(memory + (type == Fence ? 8 : ::gpu::shared_tail_at(size ? size : 4096) + ::gpu::kSharedTail), kPage) - from;
        NTSTATUS s = AddressSpace::get().map_view(view, all, MEM_MAPPED, type == Fence ? PAGE_READONLY : PAGE_READWRITE, kSessionFd,
                                                  from - kSessionBase, true, nullptr, wow::zero_bits());
        if (!nt_success(s)) return view = 0;
    }
    return view + (memory - from);
}
bool is_adapter(u32 h) { return h == kAdapter || (h == kGpu && two_adapters()); }
std::mutex g_mu;
std::condition_variable g_work_done;
static std::unordered_map<u32, std::shared_ptr<Object>> g_objects;
static u32 g_next = 0x80000000;

u32 add(std::shared_ptr<Object> o) {
    std::lock_guard lk(g_mu);
    g_next += 0x40;
    g_objects[g_next] = std::move(o);
    return g_next;
}
std::shared_ptr<Object> find(u32 h, Object::Type type) {
    std::lock_guard lk(g_mu);
    auto it = g_objects.find(h);
    return it != g_objects.end() && it->second->type == type ? it->second : nullptr;
}
bool drop(u32 h) {
    std::lock_guard lk(g_mu);
    return g_objects.erase(h) != 0;
}

}  // namespace dxgk
using namespace dxgk;

// D3DKMT_ENUMADAPTERS3 {Filter:64, NumAdapters:32, pAdapters}
NTSYS(NtDxgkEnumAdapters3) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    return list_adapters(c.arg(0) + 8, *gp<u64>(c.arg(0) + 0x10));
}
// D3DKMT_ENUMADAPTERS2 {NumAdapters:32, pAdapters}
NTSYS(NtGdiDdDDIEnumAdapters2) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    return list_adapters(c.arg(0), *gp<u64>(c.arg(0) + 8));
}
// D3DKMT_ENUMADAPTERS {NumAdapters:32, Adapters[16]}
NTSYS(NtGdiDdDDIEnumAdapters) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    *gp<u32>(c.arg(0)) = 16;
    return list_adapters(c.arg(0), c.arg(0) + 4);
}
// D3DKMT_OPENADAPTERFROMLUID {LUID, hAdapter out}
NTSYS(NtGdiDdDDIOpenAdapterFromLuid) {
    u64 p = c.arg(0);
    if (!p || !is_luid(gp<u32>(p))) return st::INVALID_PARAMETER;
    *gp<u32>(p + 8) = *gp<u32>(p) == kGpuLuidLow ? kGpu : kAdapter;
    return st::SUCCESS;
}
// D3DKMT_OPENADAPTERFROMHDC {hDc, hAdapter@8 out, LUID@0xC out, source@0x14 out}. Direct3D 9 finds its adapter
// this way. It gets WARP, which has Direct3D 9's driver interface too: the GPU's driver is for 10 and 11.
NTSYS(NtGdiDdDDIOpenAdapterFromHdc) {
    u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    *gp<u32>(p + 8) = kAdapter;
    gp<u32>(p + 0xC)[0] = kLuidLow;
    gp<u32>(p + 0xC)[1] = 0;
    *gp<u32>(p + 0x14) = 0;
    return st::SUCCESS;
}
NTSYS(NtGdiDdDDICloseAdapter) { return st::SUCCESS; }

// D3DKMT_QUERYADAPTERINFO {hAdapter, type, data, size:32}
NTSYS(NtGdiDdDDIQueryAdapterInfo) {
    u64 p = c.arg(0);
    if (!p || !is_adapter(*gp<u32>(p))) return st::INVALID_PARAMETER;
    bool gpu = on_gpu(*gp<u32>(p));
    u32 type = *gp<u32>(p + 4), size = *gp<u32>(p + 0x10);
    u64 data = *gp<u64>(p + 8);
    PN_TRACE("    adapter info %u, %u bytes", type, size);
    if (!data) return st::INVALID_PARAMETER;
    auto number = [&](u32 v) -> NTSTATUS {
        if (size < 4) return st::BUFFER_TOO_SMALL;
        std::memset(gp<void>(data), 0, size);
        *gp<u32>(data) = v;
        return st::SUCCESS;
    };
    switch (type) {
    case 0:  // UMDRIVERPRIVATE: what d3d10warp.dll wants to know of its kernel half {?, driver model,
             // flags}. Flags 8 and 0x10: it does without that half, and does not ask it
             // for its limits, so few private requests come here.
        if (size < 12) return st::BUFFER_TOO_SMALL;
        gp<u32>(data)[0] = 0;
        gp<u32>(data)[1] = 0x2000;
        gp<u32>(data)[2] = 0x1C;
        return st::SUCCESS;
    case 1:  // UMDRIVERNAME {version, name[260]}
        if (size < 0x20C) return st::BUFFER_TOO_SMALL;
        if (gpu && *gp<u32>(data) > 2) return 0xC000000F;  // for Direct3D 10 and 11 only. STATUS_NO_SUCH_FILE
        put(data + 4, gpu ? u"C:\\Windows\\System32\\pntd3d.dll" : u"C:\\Windows\\System32\\d3d10warp.dll");
        return st::SUCCESS;
    case 3:  // GETSEGMENTSIZE {dedicated video, dedicated system, shared}
        if (size < 0x18) return st::BUFFER_TOO_SMALL;
        gp<u64>(data)[0] = gp<u64>(data)[1] = 0;
        gp<u64>(data)[2] = u64(sysconf(_SC_PHYS_PAGES)) * 4096 / 2;
        return st::SUCCESS;
    case 5:  // FLIPQUEUEINFO {frames in the hardware, in software, flags}
        if (size < 12) return st::BUFFER_TOO_SMALL;
        gp<u32>(data)[0] = 1;
        gp<u32>(data)[1] = 3;
        gp<u32>(data)[2] = 0;
        return st::SUCCESS;
    case 8: case 54:  // ADAPTERREGISTRYINFO {adapter, bios, dac, chip: [260]}
        if (size < 0x820) return st::BUFFER_TOO_SMALL;
        std::memset(gp<void>(data), 0, 0x820);
        put(data, adapter_name(gpu));
        return st::SUCCESS;
    case 11: case 55: return number(0);     // CHECKDRIVERUPDATESTATUS: no driver is being replaced
    case 13: case 56: return number(gpu ? 1105 : 2000);  // DRIVERVERSION: WDDM 1.1 goes with Direct3D 11.0's driver interface, 2.0 with WARP's
    case 15: case 57: return number(gpu ? 0x3 : 0x5);   // ADAPTERTYPE: renders, and shows or is software
    case 16:  // OUTPUTDUPLCONTEXTSCOUNT {source, how many programs copy its picture}
        if (size < 8) return st::BUFFER_TOO_SMALL;
        gp<u32>(data)[1] = 0;
        return st::SUCCESS;
    case 17:  // WDDM_1_2_CAPS {preemption of graphics and of compute, flags: 0x20 software bitmaps}
        if (size < 12) return st::BUFFER_TOO_SMALL;
        gp<u32>(data)[0] = gp<u32>(data)[1] = 0;
        gp<u32>(data)[2] = 0x20;
        return st::SUCCESS;
    case 18:  // UMD_DRIVER_VERSION: as a file version
        if (size < 8) return st::BUFFER_TOO_SMALL;
        *gp<u64>(data) = 10ull << 48 | 26100ull << 16 | 1;
        return st::SUCCESS;
    case 48:  // QUERYREGISTRY {.., status@0x21c}: 2 = no such value
        if (size < 0x228) return st::BUFFER_TOO_SMALL;
        *gp<u32>(data + 0x218) = 0;
        *gp<u32>(data + 0x21C) = 2;
        return st::SUCCESS;
    case 60:  // ADAPTER_UNIQUE_GUID, as text
        if (size < 0x50) return st::BUFFER_TOO_SMALL;
        put(data, gpu ? u"{504E5400-0001-4000-8000-000000000002}" : u"{504E5400-0001-4000-8000-000000000001}");
        return st::SUCCESS;
    case 61: case 62:  // NODEPERFDATA, ADAPTERPERFDATA: no clocks or temperatures to tell
        std::memset(gp<void>(data), 0, size);
        return st::SUCCESS;
    case 65: case 66:  // DRIVER_DESCRIPTION
        if (size < 0x2000) return st::BUFFER_TOO_SMALL;
        put(data, adapter_name(gpu));
        return st::SUCCESS;
    // What later driver models can do besides, overlays and flips: none of it.
    case 19: case 20: case 22: case 23: case 25: case 27: case 28: case 38: case 39: case 40: case 43: case 44: case 45: case 46:
    case 58: case 59: case 68: case 70: case 71: case 72: case 73: case 74: case 75: case 76: case 77: case 80: case 81:
        std::memset(gp<void>(data), 0, size);
        return st::SUCCESS;
    case 24: return number(4);              // how the GPU addresses memory: each process has its own addresses
    case 30: return number(1);              // PHYSICALADAPTERCOUNT
    case 31:                                // PHYSICALADAPTERDEVICEIDS {index, vendor, device, ...}
        if (size < 0x1C) return st::BUFFER_TOO_SMALL;
        std::memset(gp<void>(data + 4), 0, 0x18);
        gp<u32>(data)[1] = kIds[gpu][0];
        gp<u32>(data)[2] = kIds[gpu][1];
        return st::SUCCESS;
    }
    PN_INFO("[dxgk] adapter info %u (%u bytes) is not known", type, size);
    return st::INVALID_PARAMETER;
}

// --- the display configuration (wingdi.h, DISPLAYCONFIG_*): one path, from the adapter's source 0
// to its target 0 ---

constexpr u32 kInternal = 0x80000000;  // DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL: the panel of the device

// DISPLAYCONFIG_VIDEO_SIGNAL_INFO {pixel rate, lines and pictures in a second, visible and total size, standard, line order}
static void describe_signal(u64 p) {
    const u32 w = g_config.screen_w, h = g_config.screen_h, rate = g_config.refresh_rate;
    *gp<u64>(p) = u64(w) * h * rate;
    const u32 rest[10] = {h * rate, 1, rate, 1, w, h, w, h, 255 /* some other standard */, 1 /* progressive */};
    std::memcpy(gp<void>(p + 8), rest, sizeof rest);
}

// One of QDC_ALL_PATHS 1, _ONLY_ACTIVE_PATHS 2, _DATABASE_CURRENT 4, perhaps with _VIRTUAL_MODE_AWARE 0x10
static bool valid_query(u32 flags) { return flags & 7 && !(flags & 7 & ((flags & 7) - 1)) && !(flags & ~0x17u); }

// NtUserGetDisplayConfigBufferSizes(flags, paths*, modes*)
NTSYS(NtUserGetDisplayConfigBufferSizes) {
    if (!c.arg(1) || !c.arg(2) || !valid_query(c.arg32(0))) return st::INVALID_PARAMETER;
    *gp<u32>(c.arg(1)) = 1;
    *gp<u32>(c.arg(2)) = 2;
    return st::SUCCESS;
}

// NtUserQueryDisplayConfig(flags, count of paths*, paths, count of modes*, modes, topology*, 0). On the phone the
// layouts are the public ones, which MinUser.dll passes on as they are (the desktop's user32 of 26100 takes apart
// paths of 0xd8 bytes).
NTSYS(NtUserQueryDisplayConfig) {
    const u32 flags = c.arg32(0), luid = display_luid();
    const u64 paths = c.arg(2), modes = c.arg(4), topology = c.arg(5);
    if (!windows_mobile()) return st::NOT_SUPPORTED;
    if (!valid_query(flags) || !c.arg(1) || !paths || !c.arg(3) || !modes || !topology != !(flags & 4)) return st::INVALID_PARAMETER;
    const bool fits = *gp<u32>(c.arg(1)) >= 1 && *gp<u32>(c.arg(3)) >= 2;
    *gp<u32>(c.arg(1)) = 1;
    *gp<u32>(c.arg(3)) = 2;
    if (!fits) return st::BUFFER_TOO_SMALL;
    // DISPLAYCONFIG_PATH_INFO {source {LUID, id, mode, status}, target {LUID, id, mode, technology, rotation, scaling,
    // refreshed so often, line order, there, status}, flags}
    const u32 path[18] = {luid, kLuidHigh, 0, 0, 1 /* in use */,
                          luid, kLuidHigh, 0, 1, kInternal, 1 /* not rotated */, 1 /* not scaled */, g_config.refresh_rate, 1, 1, 1, 1 /* in use */,
                          1 /* active */};
    std::memcpy(gp<void>(paths), path, sizeof path);
    // DISPLAYCONFIG_MODE_INFO {source 1 or target 2, id, LUID, the mode}
    const u32 source[16] = {1, 0, luid, kLuidHigh, u32(g_config.screen_w), u32(g_config.screen_h), 4 /* 32 bits */}, target[4] = {2, 0, luid, kLuidHigh};
    std::memcpy(gp<void>(modes), source, sizeof source);
    std::memcpy(gp<void>(modes + 0x40), target, sizeof target);
    describe_signal(modes + 0x50);
    if (topology) *gp<u32>(topology) = 1;  // DISPLAYCONFIG_TOPOLOGY_INTERNAL
    return st::SUCCESS;
}

// The adapter that shows and the one that draws: {bus, vendor, device, subsystem x 2, revision, driver model, name}
static void describe_adapters(u64 p, bool gpu) {
    for (u64 at : {p + 0x14, p + 0x340}) {
        gp<u32>(at)[1] = kIds[gpu][0];
        gp<u32>(at)[2] = kIds[gpu][1];
        gp<u32>(at)[6] = gpu ? 1105 : 2000;
        put(at + 0x1C, adapter_name(gpu));
    }
}

// NtUserDisplayConfigGetDeviceInfo(header {type, size, LUID, id})
NTSYS(NtUserDisplayConfigGetDeviceInfo) {
    u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    i32 type = *gp<i32>(p);
    u32 size = *gp<u32>(p + 4);
    if (size < 0x14) return st::INVALID_PARAMETER;
    if (type != 1 && !is_luid(gp<u32>(p + 8))) return st::INVALID_PARAMETER;
    bool gpu = *gp<u32>(p + 8) == kGpuLuidLow;
    switch (type) {
    case 1:  // GET_SOURCE_NAME
        if (size < 0x54) return st::INVALID_PARAMETER;
        put(p + 0x14, u"\\\\.\\DISPLAY1");
        return st::SUCCESS;
    case 2:  // GET_TARGET_NAME {flags, technology, ids, connector, name[64], path[128]}
        if (size < 0x1A4) return st::INVALID_PARAMETER;
        std::memset(gp<void>(p + 0x14), 0, 0x1A4 - 0x14);
        *gp<u32>(p + 0x14) = 0x2;  // edidIdsValid = 1, friendlyNameFromEdid = 0
        *gp<u32>(p + 0x18) = kInternal;
        *gp<u16>(p + 0x1C) = 0x4C2D;  // Samsung PNP ID
        *gp<u16>(p + 0x1E) = 0x0950;  // SM-G950 internal AMOLED
        put(p + 0x24, u"Internal AMOLED Display");
        put(p + 0xA4, kMonitorInterface);
        return st::SUCCESS;
    case 3:  // GET_TARGET_PREFERRED_MODE {width, height, its signal}
        if (size < 0x50) return st::INVALID_PARAMETER;
        *gp<u32>(p + 0x14) = static_cast<u32>(g_config.screen_w);
        *gp<u32>(p + 0x18) = static_cast<u32>(g_config.screen_h);
        describe_signal(p + 0x20);
        return st::SUCCESS;
    case 6:  // GET_TARGET_BASE_TYPE: what the technology is without wires and docks between
        if (size < 0x18) return st::INVALID_PARAMETER;
        *gp<u32>(p + 0x14) = kInternal;
        return st::SUCCESS;
    case -7:  // the monitor's name for who keeps settings of it: 260 characters, to us any that stays the same.
              // Windows makes it from the EDID, or without one from the adapter's ids and the target
        if (size < 0x21C) return st::INVALID_PARAMETER;
        std::memset(gp<void>(p + 0x14), 0, 0x21C - 0x14);
        put(p + 0x14, u"SAM_0950_G950_00000000_00000000_0");
        return st::SUCCESS;
    case 4:  // GET_ADAPTER_NAME
        if (size < 0x114) return st::INVALID_PARAMETER;
        put(p + 0x14, gpu ? u"\\\\?\\ROOT#PocketNT#0000" : u"\\\\?\\ROOT#BasicRender#0000");
        return st::SUCCESS;
    // To DXGI of the phone's Windows: DISPLAYCONFIG_GET_DISPLAY_INFO, the same adapters and the output. The second
    // is what the window manager asks for; it looks at the mode as well.
    case -2: case -11: {
        if (size < 0x7F0) return st::INVALID_PARAMETER;
        std::memset(gp<void>(p + 0x14), 0, size - 0x14);
        describe_adapters(p, gpu);
        if (*gp<i32>(p + 0x10) < 0) return st::SUCCESS;  // no source: only the adapter is wanted
        gp<i32>(p + 0x66C)[2] = g_config.screen_w;       // where it is on the desktop
        gp<i32>(p + 0x66C)[3] = g_config.screen_h;
        put(p + 0x67C, u"\\\\.\\DISPLAY1");
        *gp<u32>(p + 0x784) = static_cast<u32>(g_config.screen_w);
        *gp<u32>(p + 0x788) = static_cast<u32>(g_config.screen_h);
        *gp<u32>(p + 0x790) = g_config.refresh_rate;  // refreshed so often in a second,
        *gp<u32>(p + 0x794) = 1;
        *gp<u32>(p + 0x798) = 1;  // not rotated,
        *gp<u32>(p + 0x79C) = 1;  // line by line
        *gp<u32>(p + 0x7EC) = 6;  // the primary one, and no copy of another
        std::memcpy(gp<void>(p + 0x7A0), gp<void>(p + 0x66C), 16);
        *gp<u64>(p + 0x7B0) = the_monitor();
        *gp<u32>(p + 0x7B8) = 8;  // bits per colour
        constexpr u32 kSrgb[] = {655, 338, 307, 614, 154, 61, 320, 337};  // red, green, blue, white: {x, y} / 1024
        std::memcpy(gp<void>(p + 0x7C0), kSrgb, sizeof kSrgb);
        return st::SUCCESS;
    }
    case -21:  // to DXGI: the adapter, first as the one that shows, then as the one that draws
        if (size < 0x808) return st::INVALID_PARAMETER;
        std::memset(gp<void>(p + 0x14), 0, size - 0x14);
        describe_adapters(p, gpu);
        return st::SUCCESS;
    }
    PN_INFO("[dxgk] display info %d (%u bytes) is not known", type, size);
    return st::INVALID_PARAMETER;
}

// D3DKMT_CREATEDEVICE {hAdapter, .., flags@8, hDevice@0xC out, ...}
NTSYS(NtGdiDdDDICreateDevice) {
    u64 p = c.arg(0);
    if (!p || !is_adapter(*gp<u32>(p))) return st::INVALID_PARAMETER;
    auto o = std::make_shared<Object>();
    o->type = Object::Device;
    o->by_gpu = on_gpu(*gp<u32>(p));
    *gp<u32>(p + 0xC) = add(o);
    return st::SUCCESS;
}
// What the device still has goes with it. Direct3D relies on that after a loss: it frees nothing of a removed device.
NTSYS(NtGdiDdDDIDestroyDevice) {
    const u32 device = c.arg(0) ? *gp<u32>(c.arg(0)) : 0;
    if (!device || !find(device, Object::Device)) return st::INVALID_PARAMETER;
    std::vector<std::shared_ptr<Object>> left;  // ends after the lock
    std::lock_guard lk(g_mu);
    for (auto it = g_objects.begin(); it != g_objects.end();)
        if (it->first == device || it->second->device == device) left.push_back(std::move(it->second)), it = g_objects.erase(it);
        else ++it;
    if (left.size() > 1) PN_INFO("[dxgk] a device leaves %zu objects", left.size() - 1);
    return st::SUCCESS;
}

// D3DKMT_CREATECONTEXT {hDevice, node, engine, flags, data*, size, hint, hContext@0x20 out, ...}
NTSYS(NtGdiDdDDICreateContext) {
    u64 p = c.arg(0);
    auto device = p ? find(*gp<u32>(p), Object::Device) : nullptr;
    if (!device) return st::INVALID_PARAMETER;
    auto o = std::make_shared<Object>();
    o->type = Object::Context;
    o->by_gpu = device->by_gpu;
    o->size = kBuffers;
    o->owned = nt_success(AddressSpace::get().allocate(o->memory, o->size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE, {wow::zero_bits()}));
    if (!o->owned) return st::NO_MEMORY;
    *gp<u32>(p + 0x20) = add(o);
    *gp<u64>(p + 0x28) = o->memory;  // commands, allocations, patch locations
    *gp<u32>(p + 0x30) = kCommands;
    *gp<u64>(p + 0x38) = o->memory + kCommands;
    *gp<u32>(p + 0x40) = kAllocations;
    *gp<u64>(p + 0x48) = o->memory + kCommands + kAllocations * 8;
    *gp<u32>(p + 0x50) = kPatches;
    return st::SUCCESS;
}
NTSYS(NtGdiDdDDIDestroyContext) { return c.arg(0) && drop(*gp<u32>(c.arg(0))) ? st::SUCCESS : st::INVALID_PARAMETER; }

// D3DKMT_CREATEALLOCATION {hDevice, hResource, hGlobalShare, runtime data*@0x10, size, driver data*@0x20,
// size@0x28, count@0x2C, infos*@0x30, flags@0x38}; info {hAllocation, memory*@8, data*@0x10, size@0x18, ...}
NTSYS(NtGdiDdDDICreateAllocation) {
    u64 p = c.arg(0);
    if (!p || !find(*gp<u32>(p), Object::Device)) return st::INVALID_PARAMETER;
    u32 n = *gp<u32>(p + 0x2C), flags = *gp<u32>(p + 0x38);
    u64 infos = *gp<u64>(p + 0x30);
    // CreateResource, CreateShared, NonSecure, RestrictSharedAccess, NtSecuritySharing, SwapChainBackBuffer
    if (flags & ~0x457u) PN_INFO("[dxgk] allocation flags %x are not known", flags & ~0x457u);
    std::shared_ptr<Object> resource;
    if (flags & 1) {  // CreateResource
        resource = std::make_shared<Object>();
        resource->type = Object::Resource;
        resource->device = *gp<u32>(p);
    } else if (u32 r = gp<u32>(p)[1]) {
        resource = find(r, Object::Resource);
        if (!resource) return st::INVALID_PARAMETER;
    }
    // To be shared, by NT handles or by a D3DKMT handle that all processes know.
    SharedThing* shared = nullptr;
    if ((flags & 3) == 3) {
        shared = new_texture(*gp<u64>(p + 0x10), *gp<u32>(p + 0x18), *gp<u64>(p + 0x20), *gp<u32>(p + 0x28));
        resource->shared = share(shared);
        if (flags & 0x10) restrict_to_maker(*shared, *gp<u32>(p));
    }
    std::vector<u32> made;
    for (u32 i = 0; i < n; ++i) {
        u64 a = infos + u64(i) * 0x28, data = *gp<u64>(a + 0x10);
        auto o = std::make_shared<Object>();
        o->type = Object::Allocation;
        o->device = *gp<u32>(p);
        if (data && *gp<u32>(a + 0x18) >= sizeof o->what) std::memcpy(&o->what, gp<void>(data), sizeof o->what);
        o->size = o->what.size;
        o->memory = *gp<u64>(a + 8);
        PN_TRACE("    allocation kind %u %ux%u format %u pitch %u: %u bytes", o->what.kind, o->what.width, o->what.height, o->what.format,
                 o->what.pitch, o->what.size);
        if (shared && !o->memory) {
            o->shared = resource->shared;
            o->memory = add_part(*shared, o->size ? o->size : 4096, data, *gp<u32>(a + 0x18));
            if (!o->memory) {
                for (u32 h : made) drop(h);
                return st::NO_MEMORY;
            }
        }
        if (!o->memory) {
            u64 size = o->size ? o->size : 4096;
            o->owned = nt_success(AddressSpace::get().allocate(o->memory, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE, {wow::zero_bits()}));
            if (!o->owned) {
                for (u32 h : made) drop(h);
                return st::NO_MEMORY;
            }
        }
        made.push_back(*gp<u32>(a) = add(o));
    }
    if (resource) resource->parts.insert(resource->parts.end(), made.begin(), made.end());
    if (flags & 1) gp<u32>(p)[1] = add(resource);
    if (shared && !(flags & 0x40)) gp<u32>(p)[2] = name_globally(*resource->shared), seen_outside(*shared);
    return st::SUCCESS;
}

namespace {
// {hDevice, hResource, handles*, count}: the whole resource, or some allocations
NTSTATUS destroy_allocations(u64 p) {
    if (!p) return st::INVALID_PARAMETER;
    u32 r = gp<u32>(p)[1], n = *gp<u32>(p + 0x10);
    if (auto o = r ? find(r, Object::Resource) : nullptr) {
        for (u32 h : o->parts) drop(h);
        drop(r);
        return st::SUCCESS;
    }
    for (u32 i = 0; i < n; ++i) drop(gp<u32>(*gp<u64>(p + 8))[i]);
    return st::SUCCESS;
}
}  // namespace
NTSYS(NtGdiDdDDIDestroyAllocation) { return destroy_allocations(c.arg(0)); }
NTSYS(NtGdiDdDDIDestroyAllocation2) { return destroy_allocations(c.arg(0)); }

// D3DKMT_LOCK {hDevice, hAllocation, .., pages*@0x10, memory@0x18 out, flags}
NTSYS(NtGdiDdDDILock) {
    u64 p = c.arg(0);
    auto o = p ? find(gp<u32>(p)[1], Object::Allocation) : nullptr;
    if (!o) return st::INVALID_PARAMETER;
    const u64 at = o->seen();
    if (!at) return st::NO_MEMORY;
    *gp<u64>(p + 0x18) = at;
    return st::SUCCESS;
}
NTSYS(NtGdiDdDDIUnlock) { return st::SUCCESS; }
// D3DKMT_LOCK2 {hDevice, hAllocation, flags, memory@0x10 out}
NTSYS(NtGdiDdDDILock2) {
    u64 p = c.arg(0);
    auto o = p ? find(gp<u32>(p)[1], Object::Allocation) : nullptr;
    if (!o) return st::INVALID_PARAMETER;
    const u64 at = o->seen();
    if (!at) return st::NO_MEMORY;
    *gp<u64>(p + 0x10) = at;
    return st::SUCCESS;
}
NTSYS(NtGdiDdDDIUnlock2) { return st::SUCCESS; }

// D3DKMT_QUERYVIDEOMEMORYINFO {hProcess, hAdapter, group, budget@0x10, usage, reserved, can be reserved}
NTSYS(NtGdiDdDDIQueryVideoMemoryInfo) {
    u64 p = c.arg(0);
    if (!p || !is_adapter(*gp<u32>(p + 8))) return st::INVALID_PARAMETER;
    u64 total = u64(sysconf(_SC_PHYS_PAGES)) * 4096 / 2, used = 0;
    {
        std::lock_guard lk(g_mu);
        for (auto& [h, o] : g_objects)
            if (o->type == Object::Allocation) used += o->size;
    }
    bool shared = *gp<u32>(p + 0xC) == 1;  // the adapter has no memory of its own
    gp<u64>(p + 0x10)[0] = shared ? total : 0;
    gp<u64>(p + 0x10)[1] = shared ? used : 0;
    gp<u64>(p + 0x10)[2] = 0;
    gp<u64>(p + 0x10)[3] = shared ? total / 2 : 0;
    return st::SUCCESS;
}

// NtUserHwndQueryRedirectionInfo(hwnd, type, out, size): DXGI, about to show a frame, asks what DWM
// keeps of the window, and then whether there is a DWM at all.
NTSYS(NtUserHwndQueryRedirectionInfo) {
    show_composition(false);
    return 0;
}

// The frame of a flip model swap chain is used up: another one may come, and the program may draw on this
// one's texture again. Direct3D 12 waits for that by a shared fence {value@0x1E0, handle@0x1F8}.
static void frame_done(u64 p) {
    NTSTATUS s;
    if (u64 h = *gp<u64>(p + 0x1F8))
        if (auto o = ref_as<Shared>(h, pn::ObjType::Graphics, s); o && o->thing().kind == SharedThing::Fence) {
            auto f = std::make_shared<Object>();
            f->type = Object::Fence;
            f->shared = o;
            f->memory = reinterpret_cast<u64>(&o->thing().value);
            signal(f, *gp<u64>(p + 0x1E0));
        }
    if (u64 h = *gp<u64>(p + 0x160))
        if (auto sem = ref_as<Semaphore>(h, pn::ObjType::Semaphore, s)) {
            std::lock_guard lk(wait_mutex());
            sem->add(1, nullptr);
        }
}

// A present to DirectComposition. The token at 0x168 {model, ...} says how: 2 is a frame of a swap
// chain {fence value@0x178, surface handle@0x180}, 7 the end of drawing on the surfaces' texture.
static NTSTATUS present_composed(u64 p, u32 flags, const std::shared_ptr<Object>& src, bool rgba) {
    u32 model = *gp<u32>(p + 0x168);
    auto& a = src->what;
    auto f = std::make_shared<Frame>();
    f->width = static_cast<i32>(a.width);
    f->height = static_cast<i32>(a.height);
    if (model == 7) {
        f->source = src;
        f->live = gp<u8>(src->memory);
        f->pitch = a.pitch;
        show_texture(f);
        return st::SUCCESS;
    }
    if (model != 2) {
        PN_INFO("[dxgk] present flags %x with token model %u is not supported", flags, model);
        return st::NOT_SUPPORTED;
    }
    // The program may have drawn only some rectangles {count@0x494, up to 16 of them}; the rest stays as it was.
    std::vector<Rect> parts{{0, 0, f->width, f->height}};
    auto last = shown_frame(*gp<u64>(p + 0x180));
    if (u32 n = *gp<u32>(p + 0x494); n && n <= 16 && last && last->width == f->width && last->height == f->height && !last->pixels.empty()) {
        f->pixels = last->pixels;
        parts.assign(gp<Rect>(p + 0x498), gp<Rect>(p + 0x498) + n);
    } else {
        f->pixels.resize(size_t(a.width) * a.height);
    }
    for (Rect r : parts) {
        r = intersect(r, {0, 0, f->width, f->height});
        for (i32 y = r.top; y < r.bottom; ++y) {
            const u32* in = gp<u32>(src->memory + u64(y) * a.pitch);
            u32* out = f->pixels.data() + size_t(y) * a.width;
            if (!rgba) std::copy(in + r.left, in + std::max(r.left, r.right), out + r.left);
            else
                for (i32 x = r.left; x < r.right; ++x) out[x] = (in[x] & 0xFF00FF00) | (in[x] >> 16 & 0xFF) | (in[x] & 0xFF) << 16;
        }
    }
    f->opaque = a.format == 88;
    if (!show_frame(*gp<u64>(p + 0x180), f)) return st::INVALID_HANDLE;
    frame_done(p);
    return st::SUCCESS;
}

// D3DKMT_PRESENT {hContext, hWindow@8, source@0x10, hSource@0x14, hDestination, colour@0x1C, destination rect@0x20,
// source rect@0x30, sub rects@0x40, rects*@0x48, present count@0x50, interval@0x54, flags@0x58, ..., regions*@0x5A0}
NTSYS(NtGdiDdDDIPresent) {
    u64 p = c.arg(0);
    auto ctx = p ? find(*gp<u32>(p), Object::Context) : nullptr;
    auto src = p ? find(*gp<u32>(p + 0x14), Object::Allocation) : nullptr;
    u32 flags = p ? *gp<u32>(p + 0x58) : 0;
    PN_TRACE("    present to %llx, flags %x, interval %u, %u rects", p ? *gp<u64>(p + 8) : 0, flags, p ? *gp<u32>(p + 0x54) : 0, p ? *gp<u32>(p + 0x40) : 0);
    if (ctx && windows_mobile() && *gp<u32>(p + 0x168)) return present_token(p, ctx);
    if (!ctx || !src || !src->memory) return st::INVALID_PARAMETER;
    auto& a = src->what;
    // DXGI formats: B8G8R8A8, B8G8R8X8 and R8G8B8A8, each with their sRGB and typeless kin.
    bool bgra = (a.format >= 87 && a.format <= 88) || (a.format >= 90 && a.format <= 93), rgba = a.format >= 27 && a.format <= 29;
    if (!bgra && !rgba) {
        PN_INFO("[dxgk] a frame of format %u is not supported", a.format);
        return st::NOT_SUPPORTED;
    }
    Rect to = *gp<Rect>(p + 0x20), from = *gp<Rect>(p + 0x30);
    PN_TRACE("    from %d,%d,%d,%d to %d,%d,%d,%d", from.left, from.top, from.right, from.bottom, to.left, to.top, to.right, to.bottom);
    wait_until_finished(ctx);
    if (flags & 4 && !*gp<u64>(p + 8) && !*gp<u32>(p + 0x168)) {  // Flip, without a window or a token: the window manager's
        std::vector<Rect> parts;
        if (u64 list = *gp<u64>(p + 0x48)) parts.assign(gp<Rect>(list), gp<Rect>(list) + *gp<u32>(p + 0x40));
        // PresentRegionsValid: what changed since the last frame, D3DKMT_PRESENT_RGNS {dirty count, rects*@8, move count@0x10,
        // moves*@0x18} at +0x5A0 (in 15254's layout; the sub rects above cover the whole picture then). Only these parts
        // are copied: the frame buffer holds the last frame. With moves, which the window manager does not use, all is.
        if (flags & 0x400000) {
            if (u64 regions = *gp<u64>(p + 0x5A0); regions && !*gp<u32>(regions + 0x10)) {
                u32 n = *gp<u32>(regions);
                u64 rects = *gp<u64>(regions + 8);
                if (n && rects) parts.assign(gp<Rect>(rects), gp<Rect>(rects) + n);
            }
        }
        for (auto& r : parts) PN_TRACE("    part %d,%d,%d,%d", r.left, r.top, r.right, r.bottom);
        if (parts.empty() || !display().flips) parts = {{0, 0, static_cast<i32>(a.width), static_cast<i32>(a.height)}};
        if (!flip(gp<u8>(src->memory), a.pitch, static_cast<i32>(a.width), static_cast<i32>(a.height), parts, rgba, *gp<u32>(p + 0x50)))
            return st::INVALID_PARAMETER;
        frame_done(p);
        return st::SUCCESS;
    }
    if (!(flags & 1) && !*gp<u64>(p + 8)) return present_composed(p, flags, src, rgba);  // not Blt
    UserGuard lock;
    Window* w = window(*gp<u64>(p + 8));
    if (!w) return st::INVALID_PARAMETER;
    if (!(flags & 0x40)) to = Rect{0, 0, w->client().width(), w->client().height()};  // DstRectValid
    if (!(flags & 0x80)) from = Rect{0, 0, static_cast<i32>(a.width), static_cast<i32>(a.height)};  // SrcRectValid
    auto b = std::make_shared<Bitmap>();
    b->width = static_cast<i32>(a.width);
    b->height = static_cast<i32>(a.height);
    b->dib_bits = src->memory;
    b->dib_stride = a.pitch;
    u64 h = window_dc(w, false);
    if (auto d = dc_get(h)) put_frame(*d, to, *b, from, rgba);
    release_dc(h);
    if (!(flags & 1)) frame_done(p);
    return st::SUCCESS;
}

// D3DKMT_CREATEDCFROMMEMORY {memory*, format, width, height, pitch, hdc, colours*, hDc@0x28 out, hBitmap out}
NTSYS(NtGdiDdDDICreateDCFromMemory) {
    u64 p = c.arg(0);
    if (!p || !*gp<u64>(p)) return st::INVALID_PARAMETER;
    u32 format = *gp<u32>(p + 8);
    if (format != 21 && format != 22) {  // A8R8G8B8, X8R8G8B8
        PN_INFO("[dxgk] a DC on format %u is not supported", format);
        return st::INVALID_PARAMETER;
    }
    auto b = std::make_shared<Bitmap>();
    b->width = gp<i32>(p + 0xC)[0];
    b->height = gp<i32>(p + 0xC)[1];
    b->dib_bits = *gp<u64>(p);
    b->dib_stride = gp<u32>(p + 0xC)[2];
    if (b->width <= 0 || b->height <= 0 || b->dib_stride < u32(b->width) * 4) return st::INVALID_PARAMETER;
    *gp<u64>(p + 0x30) = gdi_insert(b);
    *gp<u64>(p + 0x28) = new_dc(b, true)->handle;
    return st::SUCCESS;
}
// {hDc, hBitmap}
NTSYS(NtGdiDdDDIDestroyDCFromMemory) {
    u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    gdi_delete(gp<u64>(p)[0]);
    gdi_delete(gp<u64>(p)[1]);
    return st::SUCCESS;
}

// What the context's next commands may draw into: the shared allocations that it has named so far, and these.
std::vector<std::shared_ptr<Drawing>> drawings(Object& context, std::vector<std::shared_ptr<Object>> named) {
    std::vector<std::shared_ptr<Drawing>> all;
    std::lock_guard lk(g_mu);
    std::erase_if(context.drawn, [](auto& w) { return w.expired(); });
    for (auto& a : named)
        if (std::none_of(context.drawn.begin(), context.drawn.end(), [&](auto& w) { return w.lock() == a; })) context.drawn.push_back(a);
    for (auto& w : context.drawn)
        if (auto a = w.lock()) all.push_back(std::make_shared<Drawing>(std::move(a)));
    return all;
}

// D3DKMT_RENDER {hContext, offset, length, allocations, patches, commands*@0x18 out, size, list*@0x28 out,
// size, patches*@0x38 out, size, flags@0x44, ...}
NTSYS(NtGdiDdDDIRender) {
    u64 p = c.arg(0);
    auto o = p ? find(*gp<u32>(p), Object::Context) : nullptr;
    if (!o) return st::INVALID_PARAMETER;
    // d3d10warp.dll draws by itself, on threads of its own. What it sends is SYNC {size, start event@8, done event@0x10}:
    // the first is set when it is the turn of these commands, and the context goes on when the program has set the
    // second. Each may be nought. It looks for SYAK in the same place.
    u32* command = gp<u32>(o->memory + gp<u32>(p)[1]);
    // In the list behind them: {allocation, 1 if the commands draw into it}. WARP names a shared texture there with the first
    // commands that use it, and then no more, or not before the next turn with its mutex, also when it draws into what it has
    // only read before [observed]. So the context remembers, and whatever a program uses counts as drawn into. The window
    // manager is the exception: it reads the programs' pictures and draws into none of them.
    const u32* list = gp<u32>(o->memory + kCommands);
    std::vector<std::shared_ptr<Object>> named;
    for (u32 i = 0; i < std::min(gp<u32>(p)[3], kAllocations); ++i)
        if (auto a = find(list[i * 2], Object::Allocation); a && a->shared && (list[i * 2 + 1] & 1 || !dcomp::window_manager())) named.push_back(a);
    if (gp<u32>(p)[2] >= 0x18 && command[0] == 0x434E5953 && command[1] == 0x18) {
        Work w{Work::Commands, {}, {}, nullptr, nullptr};
        w.drawing = drawings(*o, std::move(named));
        NTSTATUS s = st::SUCCESS;
        if (u64 h = *reinterpret_cast<u64*>(command + 2)) w.event = ref_as<pn::Event>(h, pn::ObjType::Event, s);
        if (u64 h = *reinterpret_cast<u64*>(command + 4); h && nt_success(s)) w.done = ref_as<pn::Event>(h, pn::ObjType::Event, s);
        if (!nt_success(s)) return s;
        if (w.done) w.releases = w.done->releases();
        command[0] = 0x4B415953;
        command[1] = 8;
        give(o, std::move(w));
    } else {
        PN_INFO("[dxgk] command %08x (%u bytes) is not known", command[0], gp<u32>(p)[2]);
    }
    *gp<u64>(p + 0x18) = o->memory;
    *gp<u32>(p + 0x20) = kCommands;
    *gp<u64>(p + 0x28) = o->memory + kCommands;
    *gp<u32>(p + 0x30) = kAllocations;
    *gp<u64>(p + 0x38) = o->memory + kCommands + kAllocations * 8;
    *gp<u32>(p + 0x40) = kPatches;
    return st::SUCCESS;
}

// D3DKMT_FLUSHHEAPTRANSITIONS {hAdapter}
NTSYS(NtGdiDdDDIFlushHeapTransitions) { return st::SUCCESS; }
// D3DKMT_MARKDEVICEASERROR {hDevice, reason}: Direct3D gives the device up, most likely because of an answer of ours.
NTSYS(NtGdiDdDDIMarkDeviceAsError) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    PN_INFO("[dxgk] a program gives its device up, reason %u", gp<u32>(c.arg(0))[1]);
    return st::SUCCESS;
}

// D3DKMT_GETDEVICESTATE {hDevice, type, state}
NTSYS(NtGdiDdDDIGetDeviceState) {
    u64 p = c.arg(0);
    if (!p || !find(*gp<u32>(p), Object::Device)) return st::INVALID_PARAMETER;
    switch (gp<u32>(p)[1]) {
    case 1: gp<u32>(p)[2] = 1; return st::SUCCESS;  // execution: active
    case 3: gp<u32>(p)[2] = 0; return st::SUCCESS;  // reset: none happened
    case 4: flip_statistics(p + 8); return st::SUCCESS;
    case 6: *gp<u8>(p + 0xC) = 0; return st::SUCCESS;  // presents wait for nothing, so there are never too many
    }
    PN_INFO("[dxgk] device state %u is not known", gp<u32>(p)[1]);
    return st::INVALID_PARAMETER;
}

constexpr u32 kEscapeHeadMountedDisplays = 1032;

// D3DKMT_ESCAPE {hAdapter, hDevice, type, flags, data*, size, hContext}: what d3d10warp.dll tells its
// kernel half, BasicRender.sys:
//   0 {device@8, status page*@0x10, its size@0x18, 1@0x1C out, 0@0x20 out, ..., flags@0x30}  a device's start
//   1 {node@4 out, engines@8 out}  where to put a context
//   3 {2 out}  the version of all this
// and one of win32k's own, which dxgi.dll sends whenever it describes an adapter (SAdapterDesc):
//   type 1032 {adapter LUID, count@8 out, ids@0xC[16]}, hAdapter 0  the head-mounted displays on it (the name is from
//   d3dkmthk's numbering as remembered, the layout from dxgi's code): none on a phone
NTSYS(NtGdiDdDDIEscape) {
    u64 p = c.arg(0);
    if (!p) return st::INVALID_PARAMETER;
    u64 data = *gp<u64>(p + 0x10);
    u32 size = *gp<u32>(p + 0x18), code = gp<u32>(p)[2] == 0 && data && size >= 4 ? *gp<u32>(data) : ~0u;
    // pntd3d.dll names its adapter with a number of its own, whichever adapter it was loaded for.
    if (*gp<u32>(p) == kGpu && (two_adapters() || chosen_for_gpu()) && code == ::gpu::Escape::kMagic && size >= sizeof(::gpu::Escape))
        return gpu_escape(*gp<::gpu::Escape>(data));
    u32* d = gp<u32>(data);
    if (gp<u32>(p)[2] == kEscapeHeadMountedDisplays) {
        if (!data || size < 12) return st::INVALID_PARAMETER;
        d[2] = 0;
        return st::SUCCESS;
    }
    switch (code) {
    case 0:
        if (size != 0x38 || !find(gp<u32>(p)[1], Object::Device)) return st::INVALID_PARAMETER;
        d[7] = 1;
        d[8] = 0;
        return st::SUCCESS;
    case 1:
        if (size != 0x10) return st::INVALID_PARAMETER;
        d[1] = 0;
        d[2] = 1;
        return st::SUCCESS;
    case 3:
        if (size != 8) return st::INVALID_PARAMETER;
        d[1] = 2;
        return st::SUCCESS;
    }
    PN_INFO("[dxgk] escape type %u code %x, %u bytes, is not known", gp<u32>(p)[2], code, size);
    return st::NOT_SUPPORTED;
}

// D3DKMT_ISFEATUREENABLED {hAdapter, FeatureId, Result {Version:16, flags:16}}
NTSYS(NtDxgkIsFeatureEnabled) {
    if (!c.arg(0)) return st::INVALID_PARAMETER;
    *gp<u32>(c.arg(0) + 8) = 0;
    return st::SUCCESS;
}

// D3DKMT_GETPROPERTIES / SETPROPERTIES: what the video memory manager is told of processes
NTSYS(NtDxgkGetProperties) { return st::NOT_SUPPORTED; }
NTSYS(NtDxgkSetProperties) { return st::NOT_SUPPORTED; }

NTSYS(NtGdiDdDDISetProcessDeviceRemovalSupport) { return st::SUCCESS; }
NTSYS(NtGdiDdDDISetProcessSchedulingPriorityClass) { return st::SUCCESS; }  // WARP's threads are not the GPU's
// What the process state manager (PsmServiceExtHost.dll) asks and does when an app changes its state. Nobody can offer
// memory here (NtGdiDdDDIOfferAllocations is not implemented), so there is never any to take away.
// D3DKMT_QUERYPROCESSOFFERINFO {size, process@8, uniqueness@0x10, bytes that can be taken@0x18}
NTSYS(NtGdiDdDDIQueryProcessOfferInfo) {
    const u64 p = c.arg(0);
    if (!p || *gp<u32>(p) != 0x20) return st::INVALID_PARAMETER;
    *gp<u64>(p + 0x10) = *gp<u64>(p + 0x18) = 0;
    return st::SUCCESS;
}
// D3DKMT_TRIMPROCESSCOMMITMENT {size, process@8, flags@0x10, bytes wanted@0x18, bytes taken@0x20}
NTSYS(NtGdiDdDDITrimProcessCommitment) {
    const u64 p = c.arg(0);
    if (!p || *gp<u32>(p) != 0x28) return st::INVALID_PARAMETER;
    *gp<u64>(p + 0x20) = 0;
    return st::SUCCESS;
}

}  // namespace pn::win32k
