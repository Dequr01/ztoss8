// ARM32: code that a program makes itself, changes and throws away. What was translated of it must not be used again.
// link: kernelbase.dll
#include "arm32.h"
IMPORT HANDLE CreateThread(void*, u32, u32 (*)(void*), void*, u32, u32*);
IMPORT u32 WaitForSingleObject(HANDLE, u32);
IMPORT void Sleep(u32);

typedef u32 (*Function)(void);
static void make(u16* at, u32 value) {  // movs r0, #value; bx lr
    at[0] = (u16)(0x2000 | value);
    at[1] = 0x4770;
}
static u32 run(void* at) { return ((Function)((u32)at | 1))(); }

static u16* volatile shared;
static volatile u32 stop, wrong;
static volatile u32 now[3];  // one for each: a thread that lost its processor may come late, but it has to come
static u32 runner(void* mine) {  // the other thread's translator has the code as well
    u32 before = 0;
    while (!stop) {
        u32 v = run(shared);
        if (v < before) ++wrong;  // it only counts up
        before = v;
        *(volatile u32*)mine = v;
    }
    return before;
}

void start(void) {
    HANDLE self = (HANDLE)-1;
    u16* code = VirtualAlloc(0, 0x2000, 0x3000, 0x40);
    make(code, 1);
    FlushInstructionCache(self, code, 4);
    say("made: %d\n", run(code));
    make(code, 2);
    FlushInstructionCache(self, code, 4);
    say("changed: %d\n", run(code));

    u32 old, sum = 0;
    for (u32 i = 0; i < 100; ++i) {
        VirtualProtect(code, 4096, 4, &old);
        make(code, i);
        VirtualProtect(code, 4096, 0x20, &old);
        sum += run(code) == i;
    }
    say("changed under another protection: %d of 100\n", sum);

    VirtualFree(code, 0, 0x8000);
    u16* again = VirtualAlloc(code, 0x2000, 0x3000, 0x40);
    make(again, 77);
    say("another memory %s: %d\n", again == code ? "there" : "ELSEWHERE", run(again));
    VirtualFree(code, 0x2000, 0x4000);
    VirtualAlloc(code, 0x2000, 0x1000, 0x40);
    make(code, 78);
    say("decommitted between: %d\n", run(code));

    shared = code;
    make(code, 1);
    FlushInstructionCache(self, code, 4);
    HANDLE threads[3];
    for (int i = 0; i < 3; ++i) threads[i] = CreateThread(0, 0, runner, (void*)&now[i], 0, 0);
    Sleep(50);
    for (u32 v = 2; v <= 200; ++v) {
        *code = (u16)(0x2000 | v);
        FlushInstructionCache(self, code, 4);
    }
    for (int i = 0; i < 1000 && (now[0] != 200 || now[1] != 200 || now[2] != 200); ++i) Sleep(10);
    u32 last[3] = {now[0], now[1], now[2]};
    stop = 1;
    for (int i = 0; i < 3; ++i) WaitForSingleObject(threads[i], 5000);
    say("changed while others run it: %d %d %d, backwards %d times\n", last[0], last[1], last[2], wrong);
    // More code than a translator has room for: it has to begin anew.
    u32 count = 0x400000, good = 0;
    u16* much = VirtualAlloc(0, count, 0x3000, 0x40);
    for (u32 i = 0; i < count / 4; ++i) make(much + 2 * i, i & 0xFF);
    for (u32 i = 0; i < count / 4; i += 2) good += run(much + 2 * i) == (i & 0xFF);
    say("much: %x of %x\n", good, count / 8);
    ExitProcess(0);
}
