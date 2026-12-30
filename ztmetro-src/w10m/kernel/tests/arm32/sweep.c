// ARM32: the translator against another implementation of the processor. C:\t\sweep.bin has some ten thousand short pieces
// of Thumb code, each with the registers that it starts with, and what QEMU's processor makes of it, as a checksum
// (tests/sweep.py makes the file and explains it). Each piece ends with an illegal instruction, so that the handler gets all
// registers, looks at the memory, and goes on with the next one.
//   sweep.exe [FILE]    FILE: what came out, all of it, for "sweep.py compare"
// link: kernelbase.dll ntdll.dll
#include "arm32.h"
IMPORT void* AddVectoredExceptionHandler(u32, i32 (*)(Pointers*));
IMPORT HANDLE CreateFileW(const u16*, u32, u32, void*, u32, u32, HANDLE);
IMPORT int ReadFile(HANDLE, void*, u32, u32*, void*);
IMPORT HANDLE CreateFileMappingW(HANDLE, void*, u32, u32, u32, const u16*);
IMPORT void* MapViewOfFile(HANDLE, u32, u32, u32, u32);
IMPORT const u16* GetCommandLineW(void);
IMPORT void NtContinue(Registers*, int);

enum {
    kData = 0x30000000, kDataSize = 0x4000,    // what the registers point into; around it is nothing
    kStack = 0x30100000, kStackSize = 0x20000,
    kStackTop = kStack + 0x18800,              // the memory is compared from the stack pointer up to here
    kStackLow = kStackTop - 0x1000,            // and the handler has what is below kStack + 0x10000
    kCode = 0x31000000, kSlots = 2048, kSlot = 32,  // the pieces, a batch at a time
    kAlone = 0x31100000, kAloneSize = 0x20000,      // for those that branch: illegal instructions all around
};
typedef struct { u32 r[13], sp, lr, cpsr, fpscr, zero; u64 d[32]; } State;
typedef struct { u32 state, want, pc; u16 halfwords, alone; u16 code[12]; } Case;
typedef struct { u32 magic, states, cases, zero; } Head;
typedef struct { u32 status, address, pc, data, stack, zero; State s; } Result;

static u32 fresh(u32 i) { return (i * 0x01000193u) ^ 0x5A5A1234u; }
static u16 illegal(u32 i) { return (u16)(0xDE10 + (i * 37) % 0x60); }
static u32 rotated(u32 h, u32 w) { h = (h ^ w) * 0x9E3779B1u; return h << 13 | h >> 19; }

static const Head* head;
static const State* states;
static const Case* cases;
static Result* results;
static u32 now, wrong, fresh_data;
static Registers home;
static int running;

static void copy(void* to, const void* from, u32 words) { for (u32 i = 0; i < words; ++i) ((u32*)to)[i] = ((const u32*)from)[i]; }

static void place(const Case* c) {
    u16* at = (u16*)c->pc;
    u32 i = 0;
    for (; i < c->halfwords; ++i) at[i] = c->code[i];
    if (!c->alone) for (; (u32)(at + i) & (kSlot - 1); ++i) at[i] = illegal((u32)(at + i) >> 1);
}

static void begin(Registers* r) {
    const Case* c = &cases[now];
    if (c->alone) {
        if (now && cases[now - 1].alone) for (u32 i = 0; i < 12; ++i) ((u16*)cases[now - 1].pc)[i] = illegal((cases[now - 1].pc >> 1) + i);
        place(c);
        FlushInstructionCache((HANDLE)-1, (void*)(c->pc - 64), 256);
    } else if (now % kSlots == 0) {
        for (u32 i = 0; i < kSlots * kSlot / 2; ++i) ((u16*)kCode)[i] = illegal((kCode >> 1) + i);
        for (u32 i = now; i < head->cases && i < now + kSlots && !cases[i].alone; ++i) place(&cases[i]);
        FlushInstructionCache((HANDLE)-1, (void*)kCode, kSlots * kSlot);
    }
    for (u32 a = kStackLow; a < kStackTop; a += 4) *(u32*)a = fresh(a >> 2);
    const State* s = &states[c->state];
    copy(r->r, s->r, 13);
    r->sp = s->sp, r->lr = s->lr, r->pc = c->pc | 1, r->cpsr = (r->cpsr & 0x1F) | 0x20 | s->cpsr, r->fpscr = s->fpscr;
    copy(r->d, s->d, 64);
}

static u32 data_sum(void) {
    u32 h = 0;
    for (u32 i = 0; i < kDataSize / 4; ++i) h = rotated(h, ((u32*)kData)[i]);
    return h;
}

// On a stack of its own (enter): that of the piece of code is written anew each time, with all that the exception has left there.
__attribute__((used)) static void handler(const Pointers* p) {
    static Registers next;
    Registers* r = &next;
    copy(r, p->registers, sizeof next / 4);
    if (!running) {
        copy(&home, r, sizeof home / 4);
        running = 1;
        begin(r);
        NtContinue(r, 0);
    }
    Result* o = &results[now];
    o->status = p->record->code;
    o->address = p->record->code == 0xC0000005 ? p->record->info[1] : 0;
    o->pc = r->pc & ~1u;
    copy(o->s.r, r->r, 13);
    o->s.sp = r->sp, o->s.lr = r->lr, o->s.cpsr = r->cpsr & 0xFE0FFC00, o->s.fpscr = r->fpscr, o->s.zero = 0;
    copy(o->s.d, r->d, 64);
    o->data = data_sum();
    if (o->data != fresh_data) for (u32 i = 0; i < kDataSize / 4; ++i) ((u32*)kData)[i] = fresh((kData >> 2) + i);
    o->stack = 0;
    for (u32 a = r->sp & ~3u; a >= kStackLow && a < kStackTop; a += 4) o->stack = rotated(o->stack, *(u32*)a);
    u32 h = 0;
    for (u32 i = 0; i < sizeof *o / 4; ++i) h = rotated(h, ((u32*)o)[i]);
    if (h != cases[now].want && ++wrong <= 12) {
        const Case* c = &cases[now];
        put("  other: ", 9);
        for (u32 i = 0; i < c->halfwords; ++i) {
            char t[5];
            for (int k = 0; k < 4; ++k) t[k] = "0123456789abcdef"[c->code[i] >> (12 - 4 * k) & 15];
            t[4] = ' ';
            put(t, 5);
        }
        say("(number %d, %x at +%d)\n", now, o->status, o->pc - c->pc);
    }
    if (++now == head->cases) copy(r, &home, sizeof home / 4), r->pc += 2;
    else begin(r);
    NtContinue(r, 0);
}
__attribute__((naked)) static i32 enter(Pointers* p) { __asm__("ldr sp, =0x30110000\n b handler\n .ltorg"); }

static u16 in_name[] = u"C:\\t\\sweep.bin";

void start(void) {
    u32 n = 0;
    const u16* arg = GetCommandLineW();
    for (int quoted = 0; *arg && (*arg != ' ' || quoted); ++arg) quoted ^= *arg == '"';
    while (*arg == ' ') ++arg;
    HANDLE in = CreateFileW(in_name, 0x80000000, 1, 0, 3, 0, 0);
    u8* file = VirtualAlloc(0, 8 << 20, 0x3000, 4);
    if (in == (HANDLE)-1 || !file || !ReadFile(in, file, 8 << 20, &n, 0)) { say("skipped: no sweep.bin\n"); ExitProcess(1); }
    head = (const Head*)file, states = (const State*)(head + 1), cases = (const Case*)(states + head->states);
    if (head->magic != 0x33505753 || n != (u32)((const u8*)(cases + head->cases) - file)) { say("sweep.bin is not as it should be\n"); ExitProcess(1); }
    HANDLE to = *arg ? CreateFileW(arg, 0xC0000000, 0, 0, 2, 0, 0) : (HANDLE)-1;  // it is there even if a piece ends the process
    results = MapViewOfFile(CreateFileMappingW(to, 0, 4, 0, head->cases * sizeof(Result), 0), 6, 0, 0, 0);
    if (!results || VirtualAlloc((void*)kData, kDataSize, 0x3000, 4) != (void*)kData || VirtualAlloc((void*)kStack, kStackSize, 0x3000, 4) != (void*)kStack ||
        VirtualAlloc((void*)kCode, kSlots * kSlot, 0x3000, 0x40) != (void*)kCode || VirtualAlloc((void*)kAlone, kAloneSize, 0x3000, 0x40) != (void*)kAlone) {
        say("no room: %d\n", GetLastError());
        ExitProcess(1);
    }
    for (u32 i = 0; i < kDataSize / 4; ++i) ((u32*)kData)[i] = fresh((kData >> 2) + i);
    for (u32 i = 0; i < kAloneSize / 2; ++i) ((u16*)kAlone)[i] = illegal((kAlone >> 1) + i);
    fresh_data = data_sum();
    AddVectoredExceptionHandler(1, enter);
    u32* teb;
    __asm__("mrc p15, 0, %0, c13, c0, 2" : "=r"(teb));
    if (teb[2] >= kStack || teb[1] >= kStack) { say("no room above the stack\n"); ExitProcess(1); }
    teb[1] = kStack + kStackSize;  // ntdll goes on only where the stack pointer is between the two
    __asm__ volatile(".inst.n 0xde10" ::: "memory");
    say("%d pieces of code, %d with another result\n", now, wrong);
    ExitProcess(wrong != 0);
}
