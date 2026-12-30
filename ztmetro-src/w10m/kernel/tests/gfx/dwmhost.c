// What dwm.exe takes from mobileui.dll, without the phone's shell: it starts the compositor of dwmcore.dll and shows
// one picture on the whole screen, which is green at the top and fades to grey at the bottom. mdwm.dll of the image also does
// without the shell, but gives the compositor nothing to show.
//
// Used by the debug option for API sets: api-ms-win-composition-redirection-l1-1-0=dwmhost.dll and the same for
// api-ms-win-composition-windowmanager-l1-1-0.
//
// The interfaces are not public. Their methods are known by their places, from how dwmmobile.dll of the same image uses
// them (InitializeDesktopRenderTarget, GenerateDesktopBackground, CDisjointTopology); the names here are ours.
// link: dcomp.dll dwmcore.dll minuser.dll kernelbase.dll ntdll.dll
#include "../src/test.h"
#include "note.h"

IMPORT i32 DCompositionCreateDevice2(void* rendering, const GUID*, void** device);
IMPORT i32 MilCompositionEngine_Initialize(u32 flags, void* co_renderer, void** engine);
IMPORT i32 MilCompositionEngine_Uninitialize(void* engine);
IMPORT i32 MilConnection_CreateChannel(void* engine, void** channel);
IMPORT void* MonitorFromPoint(u64 point, u32 otherwise);
IMPORT int GetSystemMetrics(int);
IMPORT int CloseHandle(HANDLE);

typedef i32 HR;
#define METHOD(object, at, ...) ((HR(*)(void*, ##__VA_ARGS__))(*(void***)(object))[(at) / 8])

// Of IDCompositionDesktopDevicePartner
#define Device_Commit(d) METHOD(d, 0x18)(d)
#define Device_CreateTarget(d, iid, out) METHOD(d, 0xD8, const GUID*, void**)(d, iid, out)
#define Device_ShareTarget(d, target, out) METHOD(d, 0xE0, void*, HANDLE*)(d, target, out)
#define Device_CreateMonitor(d, flags, monitor, out) METHOD(d, 0x1A8, u32, void*, u32, void**)(d, flags, monitor, 1, out)
#define Device_CreateMonitorList(d, list, n, out) METHOD(d, 0x1B0, void**, u32, void**)(d, list, n, out)
#define Target_SetFlags(t, flags) METHOD(t, 0x20, u32)(t, flags)
#define Target_SetMonitors(t, list) METHOD(t, 0x28, void*)(t, list)
// Of IDwmChannel
#define Channel_Commit(c) METHOD(c, 0x18)(c)
#define Channel_Create(c, type, id) METHOD(c, 0x60, u32, u32*)(c, type, id)
#define Channel_Open(c, handle, type, id) METHOD(c, 0x78, HANDLE, u32, u32*)(c, handle, type, id)
#define Channel_Release(c, id) METHOD(c, 0x80, u32)(c, id)
#define Channel_Record(c, out) METHOD(c, 0x88, void**)(c, out)
#define Channel_Start(c) METHOD(c, 0xA0, u32)(c, 1)
#define Channel_SetDrawing(c, id, record) METHOD(c, 0x148, u32, void*)(c, id, record)
#define Channel_SetContent(c, visual, drawing) METHOD(c, 0x198, u32, u32)(c, visual, drawing)
#define Channel_SetRoot(c, target, visual) METHOD(c, 0x2D0, u32, u32)(c, target, visual)
#define Channel_InsertChild(c, parent, child, at) METHOD(c, 0x1B0, u32, u32, u32)(c, parent, child, at)
#define Channel_RemoveChild(c, parent, child) METHOD(c, 0x1A8, u32, u32)(c, parent, child)
#define Channel_SetGradient(c, id, from, to, stops, n) \
    METHOD(c, 0x4A0, u32, double, const double*, const double*, u32, u32, u32, u32, u64, u64, const Stop*, u64)(c, id, 1.0, from, to, 0, 0, 0, 0, 1, 2, stops, n)
#define Record_Rectangle(r, rect, brush) METHOD(r, 0x38, const float*, u32)(r, rect, brush)

enum { Gradient = 0x14, Drawing = 0x1C, Visual = 0x25, Target = 8 };  // types of resources
enum { kFlags = 0x10418 };

typedef struct { double at; float r, g, b, a; } Stop;

static const GUID kDevice = {0xD14B6158, 0xC3FA, 0x4BCE, {0x9C, 0x1F, 0xB6, 0x1D, 0x86, 0x65, 0xEA, 0xB0}};
static const GUID kTarget = {0x6C4D5135, 0x93F5, 0x4576, {0xAD, 0xF1, 0x50, 0x60, 0x10, 0x5C, 0x55, 0xBD}};

static void *g_device, *g_engine, *g_channel, *g_target;
static u32 g_root;

#define TRY(what) do { HR hr = (what); if (hr < 0) { note("dwmhost: %s: %x\n", #what, hr); return hr; } } while (0)

#ifdef WITH_CLIENT
// M4: C:\t\m4client.exe is started with its standard output going to a pipe. Each record it writes there is a handle
// of a shared visual in that process; the visual is taken over and put under the root visual, on top of the picture.
IMPORT int CreatePipe(HANDLE*, HANDLE*, void*, u32);
IMPORT int CreateProcessW(const u16*, u16*, void*, void*, int, u32, void*, const u16*, void*, void*);
IMPORT int ReadFile(HANDLE, void*, u32, u32*, void*);
IMPORT int DuplicateHandle(HANDLE, HANDLE, HANDLE, HANDLE*, u32, int, u32);
IMPORT HANDLE GetCurrentProcess(void);
IMPORT HANDLE CreateThread(void*, u64, u32 (*)(void*), void*, u32, u32*);

typedef struct { u32 kind, unused; u64 handle; } Record;  // kind 1: a shared visual
static HANDLE g_client, g_from_client;

static u32 take_visuals(void* unused) {
    (void)unused;
    Record m;
    u32 got, id, last = 0;
    HANDLE mine;
    while (ReadFile(g_from_client, &m, sizeof m, &got, 0) && got == sizeof m) {
        if (m.kind != 1) continue;
        if (!DuplicateHandle(g_client, (HANDLE)m.handle, GetCurrentProcess(), &mine, 0, 0, 3 /* and closed there */)) {
            note("dwmhost: the client's handle %p cannot be taken over: %d\n", m.handle, GetLastError());
            continue;
        }
        HR hr = 0;
        if (last) {  // of the client before this one (work/tools/gfx/gpu/surface.cpp starts several, one after the other)
            hr = Channel_RemoveChild(g_channel, g_root, last);
            Channel_Release(g_channel, last);
        }
        if (hr >= 0) hr = Channel_Open(g_channel, mine, Visual, &id);
        last = id;
        if (hr >= 0) hr = Channel_InsertChild(g_channel, g_root, id, 0);
        if (hr >= 0) hr = Channel_Commit(g_channel);
        CloseHandle(mine);
        note("dwmhost: the client's visual (handle %p) is resource %d under the root: %x\n", m.handle, id, hr);
    }
    note("dwmhost: the client has closed its output\n");
    return 0;
}

static void start_client(void) {
    struct { u32 size; void* descriptor; u32 inherit; } inheritable = {24, 0, 1};
    HANDLE write;
    if (!CreatePipe(&g_from_client, &write, &inheritable, 0)) return;
    u64 startup[13] = {0x68}, process[3] = {0};
    startup[7] = (u64)0x100 << 32;  // dwFlags (at 0x3C): STARTF_USESTDHANDLES
    startup[11] = startup[12] = (u64)write;  // hStdOutput, hStdError
    static u16 line[] = L"C:\\t\\m4client.exe";
    // DETACHED_PROCESS: dwm.exe has no console, and a console program that should get one but cannot does not start.
    if (!CreateProcessW(0, line, 0, 0, 1, 8, 0, 0, startup, process)) {
        note("dwmhost: m4client.exe does not start: %d\n", GetLastError());
        return;
    }
    CloseHandle(write);
    g_client = (HANDLE)process[0];
    CreateThread(0, 0, take_visuals, 0, 0, 0);
}
#endif

static HR show(void) {
    void *monitor, *monitors, *record;
    HANDLE shared;
    u32 target, root, brush, drawing;
    TRY(DCompositionCreateDevice2(0, &kDevice, &g_device));
    TRY(MilCompositionEngine_Initialize(15, 0, &g_engine));
    TRY(MilConnection_CreateChannel(g_engine, &g_channel));
    TRY(Channel_Start(g_channel));

    TRY(Device_CreateTarget(g_device, &kTarget, &g_target));
    TRY(Target_SetFlags(g_target, kFlags));
    TRY(Device_Commit(g_device));
    TRY(Device_ShareTarget(g_device, g_target, &shared));
    TRY(Channel_Open(g_channel, shared, Target, &target));
    CloseHandle(shared);
    TRY(Channel_Create(g_channel, Visual, &root));
    g_root = root;
    TRY(Channel_SetRoot(g_channel, target, root));
    TRY(Device_CreateMonitor(g_device, kFlags, MonitorFromPoint(0, 1), &monitor));
    TRY(Device_CreateMonitorList(g_device, &monitor, 1, &monitors));
    TRY(Target_SetMonitors(g_target, monitors));

    static const double from[2] = {0.5, 0}, to[2] = {0.5, 1};
    static const Stop stops[2] = {{0, 0, 1, 0, 1}, {1, 0.4f, 0.4f, 0.4f, 1}};
    const float all[4] = {0, 0, (float)GetSystemMetrics(0), (float)GetSystemMetrics(1)};
    TRY(Channel_Create(g_channel, Gradient, &brush));
    TRY(Channel_SetGradient(g_channel, brush, from, to, stops, 2));
    TRY(Channel_Create(g_channel, Drawing, &drawing));
    TRY(Channel_SetContent(g_channel, root, drawing));
    TRY(Channel_Record(g_channel, &record));
    TRY(Record_Rectangle(record, all, brush));
    TRY(Channel_SetDrawing(g_channel, drawing, record));
    TRY(Channel_Commit(g_channel));
    TRY(Device_Commit(g_device));
#ifdef WITH_CLIENT
    start_client();
#endif
    return 0;
}

HR DwmInitializePort(void* a, void** port, u32* b) {
    (void)a;
    *port = 0;
    *b = 0;
    return 0;
}
HR DwmInitializeEngine(void* a, void** engine) {
    (void)a;
    HR hr = show();
    *engine = g_engine;
    return hr;
}
HR DwmShutdownEngine(void** engine) {
    MilCompositionEngine_Uninitialize(*engine);
    *engine = 0;
    return 0;
}
HR DwmRenderDesktopForDDA(void) { return 0; }
HR DwmVersionCheck(void) { return 0; }
HR Nothing(void) { return 0; }
int start(void* module, u32 reason, void* reserved) {
    (void)module, (void)reason, (void)reserved;
    return 1;
}
