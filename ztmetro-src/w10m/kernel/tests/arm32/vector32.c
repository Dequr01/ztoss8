// ARM32: vectors. Whole registers from and to memory, wherever they lie; and the two modes of floating point that take turns:
// instructions on vectors always round to nearest and flush what is too small, the others do as FPSCR says.
// link: kernelbase.dll ntdll.dll
#include "arm32.h"
IMPORT void* AddVectoredExceptionHandler(u32, i32 (*)(Pointers*));
static u32 flags(void) { u32 v; __asm__ volatile("vmrs %0, fpscr" : "=r"(v)); return v; }
static void set(u32 v) { __asm__ volatile("vmsr fpscr, %0" ::"r"(v)); }
static u8 from[96], to[96];
static int same(const u8* a, const u8* b, u32 n) { for (u32 i = 0; i < n; ++i) if (a[i] != b[i]) return 0; return 1; }
static void clear(void) { for (u32 i = 0; i < sizeof to; ++i) to[i] = 0xEE; }
// n bytes arrived at `at`, and nothing beside them has changed
static int only(u32 at, const u8* what, u32 n) {
    for (u32 i = 0; i < sizeof to; ++i) if (to[i] != (i >= at && i < at + n ? what[i - at] : 0xEE)) return 0;
    return 1;
}

static u8* page;
static u32 seen[4];
static i32 handler(Pointers* p) {
    seen[0] = p->record->code;
    seen[1] = p->registers->r[1] - (u32)page;
    p->registers->r[1] = (u32)from;
    return -1;
}

void start(void) {
    for (u32 i = 0; i < sizeof from; ++i) from[i] = (u8)(i * 7 + 1);
    u32 ok = 0;
#define MOVE(bit, n, load, store) do { clear(); u8 *a = from + 3, *b = to + 5; \
        __asm__ volatile(load "\n" store "\n" : "+r"(a), "+r"(b) :: "memory", "q0", "q1", "q2", "q3", "q8", "q9", "r3"); \
        if (only(5, from + 3, n)) ok |= 1u << bit; } while (0)
    MOVE(0, 8, "vld1.8 {d1}, [%0]", "vst1.8 {d1}, [%1]");
    MOVE(1, 16, "vld1.8 {d2,d3}, [%0]", "vst1.8 {q1}, [%1]");
    MOVE(2, 16, "vld1.8 {d3,d4}, [%0]", "vst1.8 {d3,d4}, [%1]");
    MOVE(3, 24, "vld1.8 {d2,d3,d4}, [%0]", "vst1.8 {d2,d3,d4}, [%1]");
    MOVE(4, 24, "vld1.8 {d1,d2,d3}, [%0]", "vst1.8 {d1,d2,d3}, [%1]");
    MOVE(5, 32, "vld1.8 {d0-d3}, [%0]", "vst1.8 {d0-d3}, [%1]");
    MOVE(6, 32, "vld1.8 {d1-d4}, [%0]", "vst1.8 {d1-d4}, [%1]");
    MOVE(7, 32, "vld1.8 {d16-d19}, [%0]", "vst1.8 {d16-d19}, [%1]");
    // loaded as one, stored as the other: the parts of a register belong together
    MOVE(8, 16, "vld1.8 {q1}, [%0]", "vst1.8 {d2}, [%1]!\n vst1.8 {d3}, [%1]");
    MOVE(9, 16, "vld1.8 {d2}, [%0]!\n vld1.8 {d3}, [%0]", "vst1.8 {q1}, [%1]");
    MOVE(10, 16, "vld1.8 {q1}, [%0]", "vmov r3, s4\n str r3, [%1]\n vmov r3, s5\n str r3, [%1, #4]\n vmov r3, s6\n str r3, [%1, #8]\n vmov r3, s7\n str r3, [%1, #12]");
    MOVE(11, 32, "vld1.8 {q0}, [%0]!\n vld1.8 {q1}, [%0]!\n sub %0, #32", "vst1.8 {q0}, [%1]!\n vst1.8 {q1}, [%1]!\n sub %1, #32");
    say("bytes: %x\n", ok);

    static u32 words[16], back[16];
    for (u32 i = 0; i < 16; ++i) words[i] = 0x01020304u * (i + 1);
    ok = 0;
    __asm__ volatile("vldmia %0, {d1-d4}\n vstmia %1, {d1-d4}\n" :: "r"(words + 1), "r"(back) : "memory", "q0", "q1", "q2");
    if (same((u8*)(words + 1), (u8*)back, 32)) ok |= 1;
    __asm__ volatile("vldr d1, [%0, #4]\n vldr d16, [%0, #12]\n vstr d16, [%1, #4]\n vstr d1, [%1, #12]\n" :: "r"(words), "r"(back) : "memory", "d1", "d16");
    if (back[1] == words[3] && back[2] == words[4] && back[3] == words[1] && back[4] == words[2]) ok |= 2;
    u32 before, after;
    __asm__ volatile("mov %0, sp\n vldmia %2, {d8-d11}\n vpush {d8-d11}\n vldr d3, [sp, #8]\n vpop {d0-d3}\n mov %1, sp\n vstmia %3, {d0-d3}\n"
                     : "=&r"(before), "=&r"(after) : "r"(words), "r"(back) : "memory", "q0", "q1", "q4", "q5");
    if (before == after && same((u8*)words, (u8*)back, 32)) ok |= 4;
    u32* end = words + 8;
    __asm__ volatile("vldmdb %0!, {d2-d5}\n vstmia %1, {d2-d5}\n" : "+r"(end) : "r"(back) : "memory", "q1", "q2");
    if (end == words && same((u8*)words, (u8*)back, 32)) ok |= 8;
    say("doubles: %x\n", ok);

    // the second half lies in a page that nobody may read: nothing is loaded, and the instruction runs again
    page = VirtualAlloc(0, 0x2000, 0x2000, 4);
    VirtualAlloc(page, 0x1000, 0x1000, 4);
    AddVectoredExceptionHandler(1, handler);
    clear();
    register u32 at __asm__("r1") = (u32)page + 0xFF8;
    __asm__ volatile("vmov.i8 q1, #0x55\n vld1.8 {q1}, [r1]!\n vst1.8 {q1}, [%1]\n" : "+r"(at) : "r"(to) : "memory", "q1");
    say("a fault in the middle: %x at %x, went on to +%x, %d\n", seen[0], seen[1], at - (u32)from, only(0, from, 16));

    // The modes. 1.1 * 1.1 differs in the last bit; 1e-38 * 0.1 is too small.
    static float a[4] = {1.1f, 1e-38f, -1.1f, 3e38f}, b[4] = {1.1f, 0.1f, 1.1f, 10.0f};
    static u32 r[40];
    const u32 first = flags() & ~0x03C0009Fu, up = first | 1u << 22;
    u32* next = r;
    set(up);
    __asm__ volatile(
        "vld1.32 {q1}, [%1]\n vld1.32 {q2}, [%2]\n"
        "vmul.f32 q0, q1, q2\n"   // nearest
        "vmul.f32 s12, s4, s8\n"  // up
        "vmul.f32 s13, s5, s9\n"
        "vmul.f32 s14, s6, s10\n"
        "vmul.f32 s15, s7, s11\n"
        "vst1.32 {q0}, [%0]!\n"
        "vmul.f32 q0, q1, q2\n"   // nearest, with memory, whole numbers and a move in between
        "vadd.i32 q8, q0, q0\n"
        "ldr r3, [%1]\n"
        "vst1.32 {q3}, [%0]!\n"
        "vmul.f32 q9, q1, q2\n"
        "vmrs r3, fpscr\n"
        "vmul.f32 s12, s4, s8\n"  // up
        "vst1.32 {q0}, [%0]!\n vst1.32 {q9}, [%0]!\n vst1.32 {d6}, [%0]!\n"
        "vmul.f32 q0, q1, q2\n"   // the last one of a block, and its rest in another
        "b 1f\n 1:\n"
        "vmul.f32 s12, s4, s8\n"
        "vst1.32 {q0}, [%0]!\n vst1.32 {d6}, [%0]!\n str r3, [%0]\n"
        : "+r"(next) : "r"(a), "r"(b) : "memory", "r3", "q0", "q1", "q2", "q3", "q8", "q9");
    const u32 mode = flags();
    set(first);
    say("vectors: %x %x %x %x\n", r[0], r[1], r[2], r[3]);
    say("one by one, up: %x %x %x %x\n", r[4], r[5], r[6], r[7]);
    say("again: %d %d, %x; %d, %x\n", same((u8*)r, (u8*)(r + 8), 16), same((u8*)r, (u8*)(r + 12), 16), r[16], same((u8*)r, (u8*)(r + 18), 16), r[22]);
    say("mode %x, in between %x\n", (mode ^ first) & ~0x9Fu, (r[24] ^ first) & ~0x9Fu);
    // the same turns 20000 times, in a loop that is one block
    u32 n = 20000, wrong = 0;
    set(up);
    __asm__ volatile("vld1.32 {q1}, [%2]\n vld1.32 {q2}, [%3]\n vmul.f32 q0, q1, q2\n vmul.f32 s12, s4, s8\n vmov r3, s0\n vmov r2, s12\n"
                     "1: vmul.f32 q0, q1, q2\n vmul.f32 s13, s4, s8\n vmov r4, s0\n vmov r5, s13\n eor r4, r4, r3\n eor r5, r5, r2\n orr %1, %1, r4\n orr %1, %1, r5\n"
                     "vmul.f32 q0, q1, q2\n subs %0, %0, #1\n bne 1b\n"
                     : "+r"(n), "+r"(wrong) : "r"(a), "r"(b) : "memory", "cc", "r2", "r3", "r4", "r5", "q0", "q1", "q2", "q3");
    set(first);
    say("in a loop: %x wrong\n", wrong);
    ExitProcess(0);
}
