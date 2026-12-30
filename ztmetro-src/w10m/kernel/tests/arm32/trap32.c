// ARM32: what 32-bit code causes, and what its handler sees of it. The registers have to be those before the
// instruction, whatever was translated together with it, and what the handler changes in them counts.
// link: kernelbase.dll ntdll.dll
#include "arm32.h"

IMPORT void* AddVectoredExceptionHandler(u32, i32 (*)(Pointers*));
IMPORT u32 QueueUserAPC(void (*)(u32), HANDLE, u32);
IMPORT HANDLE GetCurrentThread(void);
IMPORT u32 SleepEx(u32, int);
IMPORT HANDLE CreateWaitableTimerW(void*, int, const u16*);
IMPORT int SetWaitableTimer(HANDLE, const i64*, i32, void (*)(void*, u32, u32), void*, int);
IMPORT u32 DbgPrint(const char*, ...);
IMPORT void RaiseException(u32, u32, u32, const u32*);

typedef struct { u32 internal, high; u32 offset, offset_high; HANDLE event; } Overlapped;
IMPORT HANDLE CreateFileW(const u16*, u32, u32, void*, u32, u32, HANDLE);
IMPORT int ReadFileEx(HANDLE, void*, u32, Overlapped*, void (*)(u32, u32, Overlapped*));

static u8* low;           // three pages, the one in the middle not accessible
static Registers seen;    // at the last exception
static volatile Record what;
static enum { Skip, Repair, Return } then;
static u32 repair;

static u32 it_of(u32 cpsr) { return (cpsr >> 25 & 3) | (cpsr >> 8 & 0xFC); }

static i32 handler(Pointers* p) {
    seen = *p->registers;
    seen.pc &= ~1u;  // wow64.dll sets the bit for Thumb there, not in the record
    memcpy((void*)&what, p->record, sizeof what);
    if (then == Skip) {  // a Thumb instruction with these bits has 4 bytes
        u16 first = *(u16*)seen.pc;
        p->registers->pc += (first >> 11) >= 0x1D ? 4 : 2;
        u32 it = it_of(seen.cpsr);  // in an IT block that goes on too
        it = it & 7 ? (it & 0xE0) | (it << 1 & 0x1F) : 0;
        p->registers->cpsr = (seen.cpsr & ~0x0600FC00) | (it & 3) << 25 | (it & 0xFC) << 8;
    }
    if (then == Repair) p->registers->r[0] = repair;
    if (then == Return) p->registers->pc = p->registers->lr;
    return -1;
}

// Code that sets r1 and the flags, faults, and sets them once more. r0 is the address. Returns r1.
#define PROBE(name, fault)                                                                                             \
    extern char name##_at[];                                                                                           \
    __attribute__((naked, noinline)) static u32 name(void* at) {                                                       \
        __asm__("push {r4-r11, lr}\n vpush {d8-d11}\n mov r4, #0x44\n mov r5, #0x55\n mov r6, #0x66\n mov r7, #0x77\n" \
                "vmov d8, r4, r5\n vmov d9, r6, r7\n movs r1, #1\n subs r2, r1, #1\n" #name "_at: " fault             \
                "\n movs r1, #2\n vpop {d8-d11}\n mov r0, r1\n pop {r4-r11, pc}\n");                                  \
    }
PROBE(load, "ldr r2, [r0]")
PROBE(store_after, "str r1, [r0], #4")
PROBE(load_before, "ldr r2, [r0, #-8]!")
PROBE(load_many, "ldmia r0!, {r4, r5, r6, r7}")
PROBE(load_base, "ldmia r0, {r0, r4, r5}")
PROBE(store_many, "stmdb r0!, {r4, r5, r6, r7}")
PROBE(store_two, "strd r4, r5, [r0], #8")
PROBE(store_vectors, "vstmdb r0!, {d8, d9}")
PROBE(load_vectors, "vldmia r0!, {d8, d9}")
PROBE(load_exclusive, "ldrex r2, [r0]")
PROBE(load_byte, "ldrb r2, [r0]")

static void probe(const char* name, u32 (*code)(void*), void* at, char* instruction, u32 kind) {
    what.code = 0;
    then = Skip;
    u32 r = code(at);
    say("%s: %x, %s %s, at the instruction %s, base %s, r1 %d, flags %x, then r1 %d\n", name, what.code, what.info[0] == 1 ? "write" : "read",
        what.info[0] == kind && what.info[1] >= (u32)low + 4096 - (code == load_base ? 0 : 8) && what.info[1] < (u32)low + 8192 ? "there" : "ELSEWHERE",
        seen.pc == ((u32)instruction & ~1u) && what.address == seen.pc ? "yes" : "NO", seen.r[0] == (u32)at ? "kept" : "CHANGED", seen.r[1],
        seen.cpsr >> 28, r);
}

// In an IT block: the instruction runs again, and the block goes on behind it.
__attribute__((naked, noinline)) static u32 in_block(void* at) {
    __asm__("movs r1, #1\n cmp r1, #1\n ittt eq\n ldreq r2, [r0]\n moveq r1, #5\n addeq r1, r2\n mov r0, r1\n bx lr\n");
}
// With others left that are not to be done. The dispatcher of the 32-bit ntdll must not take them for its own.
__attribute__((naked, noinline)) static u32 in_block_else(void* at) {
    __asm__("movs r1, #1\n movs r2, #0\n cmp r1, #1\n iteee eq\n ldreq r2, [r0]\n movne r1, #5\n movne r1, #6\n movne r2, #7\n add r0, r1, r2\n bx lr\n");
}
__attribute__((naked, noinline)) static u32 illegal_in_block(void* at) {
    __asm__("movs r1, #1\n cmp r1, #1\n itet eq\n .inst.n 0xde11\n movne r1, #5\n addeq r1, #8\n mov r0, r1\n bx lr\n");
}
__attribute__((naked, noinline)) static u32 call_nothing(void) {
    __asm__("push {r4, lr}\n movs r3, #0\n blx r3\n mov r0, #9\n pop {r4, pc}\n");
}
__attribute__((naked, noinline)) static u32 store_exclusive(void* from, void* to) {
    __asm__("ldrex r2, [r0]\n str r2, [r0]\n ldrex r2, [r0]\n strex r3, r2, [r0]\n mov r0, r3\n bx lr\n");
}
#define UDF(name, n) __attribute__((naked, noinline)) static u32 name(void* at) { __asm__("mov r0, #7\n udf #" #n "\n bx lr\n"); }
UDF(illegal, 0x11)
UDF(breakpoint, 0xfe)
UDF(assertion, 0xfc)
UDF(divide, 0xf9)

static void trap(const char* name, u32 (*code)(void*), void* at) {
    what.code = 0;
    then = Skip;
    u32 r = code(at);
    say("%s: %x with %d parameters, at the instruction %s, returned %d\n", name, what.code, what.count,
        what.address == seen.pc && *(u16*)seen.pc >> 8 == 0xDE ? "yes" : "NO", r);
}

static volatile i32 calls, last, fired, read;
static void user_apc(u32 argument) { last = (i32)argument; ++calls; }
static void timer_apc(void* argument, u32 low_part, u32 high) { ++*(volatile i32*)argument; }
static void read_apc(u32 error, u32 bytes, Overlapped* o) { read = (i32)bytes; }

void start(void) {
    AddVectoredExceptionHandler(1, handler);
    low = VirtualAlloc(0, 3 * 4096, 0x3000, 4);
    u32 old;
    VirtualProtect(low + 4096, 4096, 1, &old);
    u8 *middle = low + 4096, *high = low + 8192;
    probe("load", load, middle, load_at, 0);
    probe("store and add", store_after, middle, store_after_at, 1);
    probe("subtract and load", load_before, high + 4, load_before_at, 0);
    probe("load many", load_many, middle - 8, load_many_at, 0);
    probe("load many with the base", load_base, middle, load_base_at, 0);
    probe("store many", store_many, high + 8, store_many_at, 1);
    probe("store two", store_two, middle, store_two_at, 1);
    probe("store vectors", store_vectors, high + 8, store_vectors_at, 1);
    probe("load vectors", load_vectors, middle - 8, load_vectors_at, 0);
    probe("load exclusive", load_exclusive, middle, load_exclusive_at, 0);
    probe("load a byte", load_byte, high - 1, load_byte_at, 0);

    then = Repair, repair = (u32)high;
    *(u32*)high = 100;
    u32 r = in_block(middle);
    say("in an IT block: r1 %d, flags %x, returned %d\n", seen.r[1], seen.cpsr >> 28, r);
    r = in_block_else(middle);
    say("with others left: IT %x, returned %d\n", it_of(seen.cpsr), r);
    VirtualProtect(middle, 4096, 2, &old);  // read only
    then = Skip, what.code = 0;
    *(volatile u32*)middle = 1;
    say("read only: %x, %s\n", what.code, what.info[0] == 1 ? "write" : "read");

    trap("illegal", illegal, 0);
    trap("breakpoint", breakpoint, 0);
    trap("assertion", assertion, 0);
    trap("division by zero", divide, 0);

    trap("illegal in an IT block", illegal_in_block, 0);
    say("  IT %x\n", it_of(seen.cpsr));

    then = Return;
    r = call_nothing();
    say("call of address 0: %x at %x, returned %d\n", what.code, what.address, r);
    ((void (*)(void))0x101)();
    // wow64.dll of this build makes a read of an execution
    say("no code: %x at %x, %s of %x\n", what.code, what.address, !what.info[0] ? "read" : "OTHER", what.info[1]);
    ((void (*)(void))(high + 1))();
    say("data: %x, %s, %s\n", what.code, what.address == (u32)high ? "there" : "ELSEWHERE", !what.info[0] ? "read" : "OTHER");

    then = Repair, repair = 0;
    volatile u8* page = VirtualAlloc(0, 4096, 0x3000, 0x104);  // PAGE_READWRITE | PAGE_GUARD
    what.code = 0;
    __asm__ volatile("strb %1, [%0]" ::"r"(page), "r"(7) : "r0");
    say("guard page: %x, written %d\n", what.code, *page);
    u32 args[2] = {11, 22};
    RaiseException(0xE0001234, 0, 2, args);
    say("raised: %x with %d, %d\n", what.code, what.info[0], what.info[1]);
    say("debug print: %x\n", DbgPrint("a message from %s\n", "trap32.exe"));

    QueueUserAPC(user_apc, GetCurrentThread(), 42);
    QueueUserAPC(user_apc, GetCurrentThread(), 43);
    register u32 kept __asm__("r8") = 0x12345678;
    __asm__ volatile("" : "+r"(kept));
    u32 woken = SleepEx(1000, 1);
    __asm__ volatile("" : "+r"(kept));
    say("apcs: %d, the last with %d, sleep %x, registers %s\n", calls, last, woken, kept == 0x12345678 ? "kept" : "LOST");
    HANDLE timer = CreateWaitableTimerW(0, 0, 0);
    i64 due = -100000;  // 10 ms
    SetWaitableTimer(timer, &due, 0, timer_apc, (void*)&fired, 0);
    woken = SleepEx(1000, 1);
    say("timer: %d, sleep %x\n", fired, woken);
    char data[64];
    Overlapped o = {0};
    HANDLE file = CreateFileW((const u16*)L"C:\\Windows\\System32\\ntdll.dll", 0x80000000, 1, 0, 3, 0x40000000, 0);
    int ok = ReadFileEx(file, data, sizeof data, &o, read_apc);
    woken = SleepEx(1000, 1);
    say("read: %d, %d bytes, sleep %x\n", ok, read, woken);
    ExitProcess(0);
}
