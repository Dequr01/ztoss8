// ARM32: far more code than a translator has room for. It is thrown away in the middle of nested calls, again and again, in
// four threads at once; every sum has to be right, and every fault where it belongs. run.sh starts this with a tiny cache.
// link: kernelbase.dll ntdll.dll
#include "arm32.h"
IMPORT void* AddVectoredExceptionHandler(u32, i32 (*)(Pointers*));
IMPORT HANDLE CreateThread(void*, u32, u32 (*)(void*), void*, u32, u32*);
IMPORT u32 WaitForSingleObject(HANDLE, u32);
IMPORT u32 GetCurrentThreadId(void);

enum { kDepth = 50, kGroups = 600, kSize = 16, kThreads = 4, kRounds = 3 };  // functions in a chain, chains, bytes each
static u8* code;
static u8* bad;

typedef struct { u32 id, faults, misplaced, wrong, group; } Worker;
static Worker workers[kThreads];

// push {r4, lr}; adds r0, #a; bl next; adds r0, #b; pop {r4, pc}. The last of a chain: ldr r2, [r1]; adds r0, #a; bx lr
static void make(void) {
    for (u32 i = 0; i < kDepth * kGroups; ++i) {
        u16* at = (u16*)(code + i * kSize);
        const u32 a = i * 7 & 0xFF, b = i * 13 & 0xFF;
        if (i % kDepth == kDepth - 1) {
            at[0] = 0x680A, at[1] = (u16)(0x3000 | a), at[2] = 0x4770;
            continue;
        }
        const u32 to = kSize - 8;  // from behind the bl to the next
        at[0] = 0xB510, at[1] = (u16)(0x3000 | a), at[2] = 0xF000, at[3] = (u16)(0xF800 | to >> 1);
        at[4] = (u16)(0x3000 | b), at[5] = 0xBD10;
    }
}
static u32 sum_of(u32 group) {
    u32 s = 0;
    for (u32 i = group * kDepth; i < (group + 1) * kDepth; ++i) s += (i * 7 & 0xFF) + (i % kDepth == kDepth - 1 ? 0 : i * 13 & 0xFF);
    return s;
}

static i32 handler(Pointers* p) {
    const u32 id = GetCurrentThreadId();
    for (Worker* w = workers; w < workers + kThreads; ++w) {
        if (w->id != id) continue;
        ++w->faults;
        const u32 last = (u32)code + (w->group * kDepth + kDepth - 1) * kSize;
        if ((p->registers->pc & ~1u) != last || p->record->info[1] != (u32)bad + w->group * 4 || p->record->code != 0xC0000005) ++w->misplaced;
        p->registers->pc += 2;
        return -1;
    }
    return 0;
}

static u32 work(void* mine) {
    static u32 good;
    Worker* w = mine;
    w->id = GetCurrentThreadId();
    for (u32 round = 0; round < kRounds; ++round)
        for (w->group = 0; w->group < kGroups; ++w->group) {
            u32 (*chain)(u32, void*) = (void*)((u32)code + w->group * kDepth * kSize | 1);
            void* at = w->group % 5 == round ? bad + w->group * 4 : &good;
            if (chain(w->group, at) != w->group + sum_of(w->group)) ++w->wrong;
        }
    return 0;
}

void start(void) {
    AddVectoredExceptionHandler(1, handler);
    code = VirtualAlloc(0, kDepth * kGroups * kSize, 0x3000, 0x40);
    bad = VirtualAlloc(0, 4096, 0x2000, 1);
    make();
    FlushInstructionCache((HANDLE)-1, code, kDepth * kGroups * kSize);
    HANDLE t[kThreads];
    for (u32 i = 0; i < kThreads; ++i) t[i] = CreateThread(0, 0, work, &workers[i], 0, 0);
    for (u32 i = 0; i < kThreads; ++i) WaitForSingleObject(t[i], 60000);
    for (u32 i = 0; i < kThreads; ++i)
        say("thread %d: %d of %d sums wrong, %d faults, %d of them elsewhere\n", i, workers[i].wrong, kRounds * kGroups, workers[i].faults, workers[i].misplaced);
    say("end\n");
    ExitProcess(0);
}
