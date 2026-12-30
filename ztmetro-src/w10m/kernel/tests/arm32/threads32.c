// ARM32: several threads at once, and what one does to another: exclusive accesses, locks, suspend, registers, the end.
// link: kernelbase.dll ntdll.dll
#include "arm32.h"
IMPORT HANDLE CreateThread(void*, u32, u32 (*)(void*), void*, u32, u32*);
IMPORT u32 WaitForSingleObject(HANDLE, u32);
IMPORT u32 WaitForMultipleObjects(u32, const HANDLE*, int, u32);
IMPORT int GetExitCodeThread(HANDLE, u32*);
IMPORT int CloseHandle(HANDLE);
IMPORT u32 SuspendThread(HANDLE);
IMPORT u32 ResumeThread(HANDLE);
IMPORT int GetThreadContext(HANDLE, Registers*);
IMPORT int SetThreadContext(HANDLE, const Registers*);
IMPORT int TerminateThread(HANDLE, u32);
IMPORT u32 QueueUserAPC(void (*)(u32), HANDLE, u32);
IMPORT u32 SleepEx(u32, int);
IMPORT void Sleep(u32);
IMPORT HANDLE CreateEventW(void*, int, int, const u16*);
IMPORT int SetEvent(HANDLE);
IMPORT u32 GetCurrentThreadId(void);
IMPORT u32 TlsAlloc(void);
IMPORT int TlsSetValue(u32, void*);
IMPORT void* TlsGetValue(u32);
IMPORT void AcquireSRWLockExclusive(void**);
IMPORT void ReleaseSRWLockExclusive(void**);
IMPORT int FlushProcessWriteBuffers(void);
typedef struct { void* a; i32 b, c; HANDLE d, e; u32 f; } Section;
IMPORT void InitializeCriticalSection(Section*);
IMPORT void EnterCriticalSection(Section*);
IMPORT void LeaveCriticalSection(Section*);

enum { kThreads = 6, kRounds = 100000 };
static volatile u32 word, plain_lock, plain_section;
static volatile u64 wide __attribute__((aligned(8)));
static volatile u8 byte;
static void* lock;
static Section section;
static u32 slot;

static u32 counter(void* id) {
    TlsSetValue(slot, id);
    for (u32 i = 0; i < kRounds; ++i) {
        __atomic_fetch_add(&word, 1, __ATOMIC_SEQ_CST);
        __atomic_fetch_add(&wide, 0x100000001ull, __ATOMIC_SEQ_CST);
        __atomic_fetch_add(&byte, 1, __ATOMIC_RELAXED);
        if (i % 10) continue;
        AcquireSRWLockExclusive(&lock);
        ++plain_lock;
        ReleaseSRWLockExclusive(&lock);
        EnterCriticalSection(&section);
        ++plain_section;
        LeaveCriticalSection(&section);
    }
    return TlsGetValue(slot) == id ? GetCurrentThreadId() : 0;
}
static u32 brief(void* n) { return (u32)n * 3; }

// It does not leave by itself: r0 counts, r1..r7 and d0 are known.
extern char spin_in[], spin_out[];
__attribute__((naked, noinline)) static u32 spin(void* unused) {
    __asm__("push {r4-r7, lr}\n movs r1, #0x11\n movs r2, #0x22\n movs r3, #0x33\n movs r4, #0x44\n movs r5, #0x55\n movs r6, #0x66\n movs r7, #0x77\n"
            "vmov d0, r5, r6\n movs r0, #0\n spin_in: adds r0, #1\n b spin_in\n spin_out: mov r0, r5\n pop {r4-r7, pc}\n");
}
static volatile u32 in_apc;
static void apc(u32 v) { in_apc += v; }
static u32 sleeper(void* unused) {
    while (SleepEx(10000, 1) != 0xC0) {}
    return 5;
}
static HANDLE never;
static u32 waiter(void* unused) { return WaitForSingleObject(never, 0xFFFFFFFF); }

void start(void) {
    HANDLE t[kThreads];
    u32 id[kThreads], code, good = 0;
    slot = TlsAlloc();
    InitializeCriticalSection(&section);
    for (int i = 0; i < kThreads; ++i) t[i] = CreateThread(0, 0, counter, (void*)(i + 1), 0, &id[i]);
    WaitForMultipleObjects(kThreads, t, 1, 20000);
    for (int i = 0; i < kThreads; ++i) good += GetExitCodeThread(t[i], &code) && code == id[i];
    u32 all = kThreads * kRounds;
    say("threads: %d of %d; words %s, 64 bits %s, bytes %s, lock %s, section %s\n", good, kThreads, word == all ? "right" : "WRONG",
        wide == all * 0x100000001ull ? "right" : "WRONG", byte == (u8)all ? "right" : "WRONG", plain_lock == all / 10 ? "right" : "WRONG",
        plain_section == all / 10 ? "right" : "WRONG");
    FlushProcessWriteBuffers();

    good = 0;
    for (u32 i = 0; i < 100; ++i) {
        HANDLE h = CreateThread(0, 0, brief, (void*)i, 0, 0);
        good += !WaitForSingleObject(h, 5000) && GetExitCodeThread(h, &code) && code == i * 3;
        CloseHandle(h);
    }
    say("one after the other: %d of 100\n", good);

    HANDLE s = CreateThread(0, 0, spin, 0, 0, 0);
    Sleep(50);
    static Registers c;
    u32 before = 0, inside = 0, grows = 0, values = 0;
    for (int i = 0; i < 100; ++i) {
        // It has to count on after each ResumeThread, but on a busy machine it may wait longer than 1 ms for a processor.
        for (int wait = 0; wait < 2000; ++wait) {
            SuspendThread(s);
            c.flags = 0x200007;
            if (!GetThreadContext(s, &c)) say("no registers: %d\n", GetLastError());
            if (c.r[0] > before) break;
            ResumeThread(s);
            Sleep(1);
        }
        inside += c.pc >= ((u32)spin_in & ~1u) && c.pc < ((u32)spin_out & ~1u);
        grows += c.r[0] > before;
        before = c.r[0];
        values += c.r[1] == 0x11 && c.r[2] == 0x22 && c.r[4] == 0x44 && c.r[7] == 0x77 && c.d[0] == 0x6600000055ull && (c.cpsr & 0x3F) == 0x30;
        ResumeThread(s);
        Sleep(1);
    }
    say("suspended 100 times: in the loop %d, counted on %d, registers right %d\n", inside, grows, values);
    SuspendThread(s);
    u32 a, b;
    GetThreadContext(s, &c), a = c.r[0];
    Sleep(20);
    GetThreadContext(s, &c), b = c.r[0];
    c.r[5] = 0x99;
    c.pc = (u32)spin_out & ~1u;
    int set = SetThreadContext(s, &c);
    ResumeThread(s);
    u32 w = WaitForSingleObject(s, 5000);
    GetExitCodeThread(s, &code);
    say("stands still: %s; set: %d, wait %x, it returned %x\n", a == b ? "yes" : "NO", set, w, code);

    HANDLE z = CreateThread(0, 0, sleeper, 0, 0, 0);
    Sleep(50);
    QueueUserAPC(apc, z, 7);
    w = WaitForSingleObject(z, 5000);
    GetExitCodeThread(z, &code);
    say("apc of another thread: %d, wait %x, it returned %d\n", in_apc, w, code);

    HANDLE f = CreateThread(0, 0, brief, (void*)4, 4, 0);  // suspended from the start
    u32 early = WaitForSingleObject(f, 50);
    c.flags = 0x200007;
    int ok = GetThreadContext(f, &c);
    say("not begun: wait %x, registers %d, start %s\n", early, ok, c.r[0] == (u32)brief ? "there" : "ELSEWHERE");
    ResumeThread(f);
    w = WaitForSingleObject(f, 5000);
    GetExitCodeThread(f, &code);
    say("begun: wait %x, it returned %d\n", w, code);

    HANDLE loop = CreateThread(0, 0, spin, 0, 0, 0), waits;
    never = CreateEventW(0, 1, 0, 0);
    waits = CreateThread(0, 0, waiter, 0, 0, 0);
    Sleep(30);
    SuspendThread(waits);
    c.flags = 0x200007;
    ok = GetThreadContext(waits, &c);
    say("in a service: registers %d, stack %s\n", ok, c.sp && !(c.sp & 7) ? "there" : "MISSING");
    ResumeThread(waits);
    TerminateThread(loop, 8);
    TerminateThread(waits, 9);
    w = WaitForSingleObject(loop, 5000);
    GetExitCodeThread(loop, &code);
    say("terminated in the loop: wait %x, %d\n", w, code);
    w = WaitForSingleObject(waits, 5000);
    GetExitCodeThread(waits, &code);
    say("terminated in a wait: wait %x, %d\n", w, code);
    CreateThread(0, 0, spin, 0, 0, 0);  // the process ends all the same
    Sleep(20);
    ExitProcess(3);
}
