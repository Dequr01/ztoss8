// M4, the second process: a blue rectangle through dcomp.dll's compositor, given to dwm.exe and then moved.
//
// It uses Windows.UI.Composition the way XAML does: an interop compositor (IInteropCompositorFactoryPartner of the
// Compositor's activation factory) whose changes go out with explicit commits of its DirectComposition device. The
// rectangle is a SpriteVisual with a CompositionColorBrush, the root of a shared visual target (the compositor
// partner's CreateSharedTarget; its CreateSharedVisual makes a plain Visual, which can have no children). The handle of
// the target is written to standard output, which m4host.dll in dwm.exe reads; it takes the handle over, opens it as a
// visual and puts that under its root, as the shell does with a window. Then the rectangle moves: only this process
// changes.
//
// For measuring the cost of composing, C:\t\m4anim.txt asks for changes in every frame afterwards: "small" moves a
// 64x64 square (the rectangle made smaller), "full" changes the colour of a second sprite that covers the whole screen.
// Each change is committed and waited for (WaitForCommitCompletion), so that changes come as fast as they are taken.
// "flood" commits without waiting, 64 changes at a time, as fast as it can: the test of the kernel's quota (quota.sh).
//
// The places of the methods are those of dcomp.dll of the image (vtables with the names of its public symbols); the
// partner interfaces are not public and their names here are ours.
// link: dcomp.dll combase.dll kernelbase.dll ntdll.dll
#include "../src/test.h"
#include "note.h"

IMPORT i32 DllGetActivationFactory(void* class_id, void** factory);
IMPORT i32 WindowsCreateString(const u16*, u32, void**);
IMPORT void Sleep(u32);
IMPORT HANDLE CreateFileW(const u16*, u32, u32, void*, u32, u32, HANDLE);
IMPORT int ReadFile(HANDLE, void*, u32, u32*, void*);
IMPORT int CloseHandle(HANDLE);

typedef i32 HR;
#define METHOD(object, at, ...) ((HR(*)(void*, ##__VA_ARGS__))(*(void***)(object))[(at) / 8])
#define QI(object, iid, out) METHOD(object, 0, const GUID*, void**)(object, iid, (void**)(out))

typedef struct { float x, y; } Vector2;
typedef struct { float x, y, z; } Vector3;
typedef struct { u8 a, r, g, b; } Color;  // Windows.UI.Color

// IInteropCompositorFactoryPartner
#define Factory_CreateInteropCompositor(f, device, callback, iid, out) \
    METHOD(f, 0x30, void*, void*, const GUID*, void**)(f, device, callback, iid, (void**)(out))
// ICompositor
#define Compositor_CreateColorBrush(c, color, out) METHOD(c, 0x40, Color, void**)(c, color, (void**)(out))
#define Compositor_CreateSpriteVisual(c, out) METHOD(c, 0xB0, void**)(c, (void**)(out))
// ICompositorPartner
#define Partner_CreateSharedTarget(p, out) METHOD(p, 0x58, void**)(p, (void**)(out))
#define Partner_OpenSharedResourceHandle(p, object, out) METHOD(p, 0x88, void*, HANDLE*)(p, object, out)
// IDCompositionDevice (of the same compositor)
#define Device_Commit(d) METHOD(d, 0x18)(d)
#define Device_WaitForCommitCompletion(d) METHOD(d, 0x20)(d)
// ISpriteVisual, IVisual
#define Sprite_PutBrush(s, brush) METHOD(s, 0x38, void*)(s, brush)
#define Visual_PutOffset(v, at) METHOD(v, 0xA8, Vector3)(v, at)
#define Visual_PutSize(v, size) METHOD(v, 0x120, Vector2)(v, size)
// ICompositionColorBrush, IContainerVisual (a SpriteVisual is one), IVisualCollection
#define ColorBrush_PutColor(b, color) METHOD(b, 0x38, Color)(b, color)
#define Container_GetChildren(c, out) METHOD(c, 0x30, void**)(c, (void**)(out))
#define Children_InsertAtTop(c, visual) METHOD(c, 0x48, void*)(c, visual)
// IVisualTargetPartner
#define Target_SetRoot(t, visual) METHOD(t, 0x20, void*)(t, visual)

static const GUID kFactoryPartner = {0x22118ADF, 0x23F1, 0x4801, {0xBC, 0xFA, 0x66, 0xCB, 0xF4, 0x8C, 0xC5, 0x1B}};
static const GUID kCompositor = {0xB403CA50, 0x7F8C, 0x4E83, {0x98, 0x5F, 0xCC, 0x45, 0x06, 0x00, 0x36, 0xD8}};
static const GUID kPartner = {0x0FFE6982, 0x5564, 0x4B01, {0xBB, 0x82, 0x7E, 0xEE, 0x54, 0x0E, 0xE1, 0xC9}};
static const GUID kDevice = {0xD14B6158, 0xC3FA, 0x4BCE, {0x9C, 0x1F, 0xB6, 0x1D, 0x86, 0x65, 0xEA, 0xB0}};
static const GUID kBrush = {0xAB0D7608, 0x30C0, 0x40E9, {0xB5, 0x68, 0xB6, 0x0A, 0x6B, 0xD1, 0xFB, 0x46}};
static const GUID kVisual = {0x117E202D, 0xA859, 0x4C89, {0x87, 0x3B, 0xC2, 0xAA, 0x56, 0x67, 0x88, 0xE3}};
static const GUID kContainer = {0x02F6BC74, 0xED20, 0x4773, {0xAF, 0xE6, 0xD4, 0x9B, 0x4A, 0x93, 0xDB, 0x32}};
static const GUID kObject = {0xBCB4AD45, 0x7609, 0x4550, {0x93, 0x4F, 0x16, 0x00, 0x2A, 0x68, 0xFD, 0xED}};

// What the compositor calls when it has changes to commit, and the like: nothing is done, the commits are ours.
static HR cb_query(void* self, const GUID* iid, void** out) { (void)iid; *out = self; return 0; }
static HR cb_count(void* self) { (void)self; return 1; }
static HR cb_nothing(void* self) { (void)self; return 0; }
static void* g_callback_methods[16] = {cb_query, cb_count, cb_count, cb_nothing, cb_nothing, cb_nothing, cb_nothing, cb_nothing,
                                       cb_nothing, cb_nothing, cb_nothing, cb_nothing, cb_nothing, cb_nothing, cb_nothing, cb_nothing};
static void* g_callback = g_callback_methods;

#define TRY(what) do { HR hr = (what); if (hr < 0) { note("m4client: %s: %x\n", #what, hr); return hr; } } while (0)

static void *g_device, *g_visual, *g_compositor;

static HR move_to(float x, float y) {
    Vector3 at = {x, y, 0};
    TRY(Visual_PutOffset(g_visual, at));
    TRY(Device_Commit(g_device));
    note("m4client: the rectangle is at %d,%d\n", (int)x, (int)y);
    return 0;
}

static HR run(void) {
    static const u16 name[] = L"Windows.UI.Composition.Compositor";
    void *class_id, *factory, *partner_factory, *compositor, *partner, *target, *color_brush, *brush, *sprite, *object;
    HANDLE handle;
    TRY(WindowsCreateString(name, sizeof name / 2 - 1, &class_id));
    TRY(DllGetActivationFactory(class_id, &factory));
    TRY(QI(factory, &kFactoryPartner, &partner_factory));
    TRY(Factory_CreateInteropCompositor(partner_factory, 0, &g_callback, &kCompositor, &compositor));
    g_compositor = compositor;
    TRY(QI(compositor, &kDevice, &g_device));
    TRY(QI(compositor, &kPartner, &partner));

    TRY(Partner_CreateSharedTarget(partner, &target));
    Color blue = {255, 0, 0, 255};
    TRY(Compositor_CreateColorBrush(compositor, blue, &color_brush));
    TRY(QI(color_brush, &kBrush, &brush));
    TRY(Compositor_CreateSpriteVisual(compositor, &sprite));
    TRY(Sprite_PutBrush(sprite, brush));
    TRY(QI(sprite, &kVisual, &g_visual));
    Vector2 size = {400, 300};
    TRY(Visual_PutSize(g_visual, size));
    TRY(Target_SetRoot(target, g_visual));
    TRY(move_to(200, 300));

    TRY(QI(target, &kObject, &object));
    TRY(Partner_OpenSharedResourceHandle(partner, object, &handle));
    struct { u32 kind, unused; u64 handle; } record = {1, 0, (u64)handle};
    u32 done;
    if (!WriteFile(GetStdHandle((u32)-11), &record, sizeof record, &done, 0)) note("m4client: no output: %d\n", GetLastError());
    note("m4client: the shared target is handle %p\n", (u64)handle);

    Sleep(6000);
    TRY(move_to(800, 1800));
    return 0;
}

// Commits without waiting. A line every two seconds says how many went through and how many failed, with the error.
static HR flood(void) {
    note("m4client: flood: commits without waiting\n");
    u32 begin = GetTickCount(), ok = 0, failed = 0;
    HR last = 0;
    for (u32 i = 0;; ++i) {
        for (u32 k = 0; k < 64; ++k) {
            Vector3 at = {(float)(64 + ((i * 64 + k) * 4) % 1280), 1800, 0};
            HR hr = Visual_PutOffset(g_visual, at);
            if (hr < 0) last = hr;
        }
        HR hr = Device_Commit(g_device);
        if (hr < 0) ++failed, last = hr;
        else ++ok;
        u32 now = GetTickCount();
        if (now - begin >= 2000) {
            note("m4client: flood: %d commits, %d failed (last error %x), in %d ms\n", ok, failed, last, now - begin);
            begin = now, ok = failed = 0, last = 0;
        }
    }
}

// Changes in every frame, as C:\t\m4anim.txt asks. A line in the log every two seconds says how many were taken.
static HR animate(void) {
    char mode[8] = {0};
    u32 got = 0;
    HANDLE f = CreateFileW(L"C:\\t\\m4anim.txt", 0x80000000, 1, 0, 3, 0, 0);
    if (f == (HANDLE)-1) return 0;
    ReadFile(f, mode, sizeof mode - 1, &got, 0);
    CloseHandle(f);
    if (mode[0] == 'f' && mode[1] == 'l') return flood();
    int full = mode[0] == 'f';
    void *brush = 0, *sprite, *visual, *container, *children, *fill;
    if (full) {
        Color red = {255, 255, 0, 0};
        TRY(Compositor_CreateColorBrush(g_compositor, red, &brush));
        TRY(QI(brush, &kBrush, &fill));
        TRY(Compositor_CreateSpriteVisual(g_compositor, &sprite));
        TRY(Sprite_PutBrush(sprite, fill));
        TRY(QI(sprite, &kVisual, &visual));
        Vector2 all = {1440, 2560};
        Vector3 corner = {-800, -1800, 0};  // the parent is the rectangle at 800,1800
        TRY(Visual_PutSize(visual, all));
        TRY(Visual_PutOffset(visual, corner));
        TRY(QI(g_visual, &kContainer, &container));
        TRY(Container_GetChildren(container, &children));
        TRY(Children_InsertAtTop(children, visual));
    } else {
        Vector2 small = {64, 64};
        TRY(Visual_PutSize(g_visual, small));
    }
    note("m4client: changes in every frame: %s\n", full ? "the whole screen" : "a 64x64 square that moves");
    u32 begin = GetTickCount(), n = 0, waits_fail = 0;
    for (u32 i = 0;; ++i) {
        if (full) {
            Color c = {255, (u8)(i & 1 ? 255 : 0), 0, (u8)(i & 1 ? 0 : 255)};
            TRY(ColorBrush_PutColor(brush, c));
        } else {
            Vector3 at = {(float)(64 + (i * 8) % 1280), 1800, 0};
            TRY(Visual_PutOffset(g_visual, at));
        }
        TRY(Device_Commit(g_device));
        if (Device_WaitForCommitCompletion(g_device) < 0 && !waits_fail++) note("m4client: WaitForCommitCompletion fails\n");
        if (waits_fail) Sleep(16);
        ++n;
        u32 now = GetTickCount();
        if (now - begin >= 2000) {
            note("m4client: %d changes in %d ms\n", n, now - begin);
            begin = now, n = 0;
        }
    }
}

int start(void) {
    HR hr = run();
    if (hr >= 0) hr = animate();
    note("m4client: %x\n", hr);
    Sleep(0xFFFFFFFF);
    ExitProcess(0);
    return 0;
}
