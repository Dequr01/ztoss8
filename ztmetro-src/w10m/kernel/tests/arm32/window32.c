// ARM32: the kernel calls into 32-bit code: window procedures, one inside another, with an exception, from another thread.
// link: kernelbase.dll ntdll.dll minuser.dll
#include "arm32.h"
typedef i32 (*Proc)(HANDLE, u32, u32, i32);
typedef struct { u32 size, style; Proc proc; i32 extra, window_extra; HANDLE instance, icon, cursor, brush; const u16 *menu, *name; HANDLE small; } Class;
typedef struct { HANDLE window; u32 message, wp; i32 lp; u32 time; i32 x, y; } Message;
IMPORT u16 RegisterClassExW(const Class*);
IMPORT HANDLE CreateWindowExW(u32, const u16*, const u16*, u32, i32, i32, i32, i32, HANDLE, HANDLE, HANDLE, void*);
IMPORT i32 DefWindowProcW(HANDLE, u32, u32, i32);
IMPORT int ShowWindow(HANDLE, int);
IMPORT int GetMessageW(Message*, HANDLE, u32, u32);
IMPORT i32 DispatchMessageW(const Message*);
IMPORT int PostMessageW(HANDLE, u32, u32, i32);
IMPORT void PostQuitMessage(int);
IMPORT u32 SetTimer(HANDLE, u32, u32, void*);
IMPORT int DestroyWindow(HANDLE);
IMPORT int GetWindowRect(HANDLE, i32*);
IMPORT int GetSystemMetrics(int);
IMPORT i32 SendMessageW(HANDLE, u32, u32, i32);
IMPORT int IsWindow(HANDLE);
IMPORT HANDLE CreateThread(void*, u32, u32 (*)(void*), void*, u32, u32*);
IMPORT u32 WaitForSingleObject(HANDLE, u32);
IMPORT int GetExitCodeThread(HANDLE, u32*);

IMPORT void* AddVectoredExceptionHandler(u32, i32 (*)(Pointers*));
IMPORT void RaiseException(u32, u32, u32, const u32*);

static u32 depth, deepest, seen, main_thread;
IMPORT u32 GetCurrentThreadId(void);

static i32 proc(HANDLE w, u32 m, u32 wp, i32 lp) {
    if (m == 0x401) return 42;
    if (m == 0x403) {  // itself again, down to nothing
        if (++depth > deepest) deepest = depth;
        i32 r = wp ? SendMessageW(w, 0x403, wp - 1, lp + 1) + 1 : lp;
        --depth;
        return r;
    }
    if (m == 0x404) return RaiseException(0xE0000404, 0, 0, 0), 11;  // the handler lets it go on
    if (m == 0x405) return GetCurrentThreadId() == main_thread ? lp * 2 : -1;
    say("  message %x (%x)\n", m, wp);
    if (m == 0x113) DestroyWindow(w);  // the timer
    if (m == 2) PostQuitMessage(7);
    return DefWindowProcW(w, m, wp, lp);
}
static i32 handler(Pointers* p) {
    if (p->record->code != 0xE0000404) return 0;
    ++seen;
    return -1;
}
static u32 other(void* w) {
    u32 sum = 0;
    for (i32 i = 0; i < 50; ++i) sum += (u32)SendMessageW(w, 0x405, 0, i);
    PostMessageW(w, 0x402, 5, 0);
    return sum;
}

void start(void) {
    main_thread = GetCurrentThreadId();
    say("screen: %d x %d\n", GetSystemMetrics(0), GetSystemMetrics(1));
    Class k = {sizeof k, 0, proc};
    k.name = L"Test";
    say("class: %s", RegisterClassExW(&k) ? "registered\n" : "failed, ");
    HANDLE w = CreateWindowExW(0, L"Test", L"A window", 0x10CF0000, 10, 20, 300, 200, 0, 0, 0, 0);
    say("window: %s, error %d\n", w ? "made" : "none", w ? 0 : GetLastError());
    if (!w) ExitProcess(1);
    i32 r[4] = {0};
    GetWindowRect(w, r);
    say("rectangle: %d %d %d %d\n", r[0], r[1], r[2], r[3]);
    say("sent: %d\n", SendMessageW(w, 0x401, 0, 0));
    i32 nested = SendMessageW(w, 0x403, 20, 100);
    say("nested: %d, %d deep\n", nested, deepest);
    AddVectoredExceptionHandler(1, handler);
    i32 back = SendMessageW(w, 0x404, 0, 0);
    say("exception inside: %d seen, returned %d\n", seen, back);
    ShowWindow(w, 5);
    HANDLE t = CreateThread(0, 0, other, w, 0, 0);
    SetTimer(w, 1, 300, 0);
    Message m;
    int got;
    while ((got = GetMessageW(&m, 0, 0, 0)) > 0) DispatchMessageW(&m);
    u32 sum = 0;
    WaitForSingleObject(t, 5000);
    GetExitCodeThread(t, &sum);
    say("of the other thread: %d\nthe end: %d, %d, window %s\n", sum, got, m.wp, IsWindow(w) ? "STILL there" : "gone");
    ExitProcess(0);
}
