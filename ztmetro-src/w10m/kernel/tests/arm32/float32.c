// ARM32: floating point: results, and the flags and modes in FPSCR, which have to last over memory accesses, calls and services.
// link: kernelbase.dll ntdll.dll
#include "arm32.h"
IMPORT void Sleep(u32);
IMPORT HANDLE CreateThread(void*, u32, u32 (*)(void*), void*, u32, u32*);
IMPORT u32 WaitForSingleObject(HANDLE, u32);
IMPORT void* AddVectoredExceptionHandler(u32, i32 (*)(Pointers*));
static u32 flags(void) { u32 v; __asm__ volatile("vmrs %0, fpscr" : "=r"(v)); return v; }
static void set(u32 v) { __asm__ volatile("vmsr fpscr, %0" ::"r"(v)); }
static volatile float zero = 0, one = 1, three = 3, tiny = 1e-38f, huge = 3e38f;
static volatile double wide = 1.0;
static volatile u32 slot[8];
static volatile float out;  // or the compiler leaves the calculation out
static u32 bits(float f) { u32 v; __asm__("vmov %0, %1" : "=r"(v) : "t"(f)); return v; }
__attribute__((noinline)) static float third(void) { return one / three; }
static u32 other(void* unused) { u32 before = flags(); volatile float x = one / zero; return before | flags() << 16; }

// The fault comes between two calculations: its context has the flag of the first, and what the handler sets counts after it.
static volatile u32 at_fault;
static i32 handler(Pointers* p) {
    at_fault = p->registers->fpscr;
    p->registers->fpscr = (at_fault & ~0x9Fu) | 1u << 22 | 2;  // up, and "by zero"
    p->registers->r[0] = (u32)&slot[0];
    return -1;
}

void start(void) {
    u32 first = flags();
    say("at the start: %x\n", first);
    set(first & ~0x9Fu);
    out = one + one;
    say("exact: %x, %x\n", bits(out), flags() & 0x9F);
    out = third();
    for (int i = 0; i < 8; ++i) slot[i] = i;  // memory in between
    say("inexact: %x, %x\n", bits(out), flags() & 0x9F);
    Sleep(1);
    say("after a service: %x\n", flags() & 0x9F);
    set(first & ~0x9Fu);
    say("cleared: %x\n", flags() & 0x9F);
    out = one / zero;
    u32 a = flags() & 0x9F; set(first & ~0x9Fu);
    out = huge * huge;
    u32 b = flags() & 0x9F; set(first & ~0x9Fu);
    out = zero / zero;
    u32 c = flags() & 0x9F, n = bits(out); set(first & ~0x9Fu);
    say("by zero %x, overflow %x, invalid %x with %x\n", a, b, c, n);
    set((first & ~0x9Fu) | 1u << 22);  // up
    u32 up = bits(third());
    set((first & ~0x9Fu) | 2u << 22);  // down
    u32 down = bits(third());
    set((first & ~0x9Fu) | 1u << 24);  // to zero what is too small
    out = tiny / three;
    u32 flushed = bits(out), f = flags() & 0x9F;
    set(first & ~(0x9Fu | 1u << 24));
    out = tiny / three;
    say("up %x, down %x, flushed %x (%x), not flushed %x\n", up, down, flushed, f, bits(out));
    set(first & ~0x9Fu);
    float s = 0;
    double d = 0;
    for (int i = 1; i <= 1000; ++i) s += one / i, d += wide / i;
    say("sums: %x, %x, flags %x\n", bits(s), (u32)(i32)(d * 1000000), flags() & 0x9F);
    __asm__ volatile("vcmp.f32 %0, %1" ::"t"(one), "t"(three));
    say("compared: %x\n", flags() >> 28);
    set(first & ~0x9Fu);
    HANDLE h = CreateThread(0, 0, other, 0, 0, 0);
    WaitForSingleObject(h, 5000);
    say("another thread leaves ours alone: %x\n", flags() & 0x9F);
    set(first & ~0x9Fu);
    AddVectoredExceptionHandler(1, handler);
    u32 modes, sum;
    __asm__ volatile("vldr s0, %2\n vldr s1, %3\n vdiv.f32 s2, s0, s1\n mov r0, #0\n ldr r1, [r0]\n vmrs %0, fpscr\n vneg.f32 s0, s0\n vdiv.f32 s2, s0, s1\n vmov %1, s2"
                     : "=&r"(modes), "=&r"(sum) : "m"(one), "m"(three) : "r0", "r1", "s0", "s1", "s2", "memory");
    set(first & ~0x9Fu);
    say("at a fault: %x, after it: %x, -1/3 upwards %x\n", at_fault, modes, sum);
    ExitProcess(0);
}
