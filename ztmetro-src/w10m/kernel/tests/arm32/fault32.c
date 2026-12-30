// ARM32: an access that fails, for every kind that is translated. The program must see the registers, flags, IT state and
// address as they are before the instruction, wherever it stands in its block: first, last, or alone in it (in an IT block).
// Not here: push and pop. If the stack itself cannot be used there is nowhere to tell the program. Nor IT blocks with both
// conditions: Windows starts the handler with the IT state of the fault, which passes only over conditions that hold. Nor the
// Thumb forms of ldab, ldah, ldaex*, stlb, stlh and stlex*: the translator does not know them (undefined instruction).
// link: kernelbase.dll ntdll.dll
// cpu: cortex-a53
#include "arm32.h"

IMPORT void* AddVectoredExceptionHandler(u32, i32 (*)(Pointers*));
IMPORT HANDLE CreateThread(void*, u32, u32 (*)(void*), void*, u32, u32*);
IMPORT u32 WaitForSingleObject(HANDLE, u32);
IMPORT u32 GetCurrentThreadId(void);

typedef struct { u32 r[13], flags, code, pad; u64 d[32]; } Set;
Set in, out;
u32 saved_sp;
void go(void);   // loads `in`, goes to in.code; what is there ends with a branch to `done`, which fills `out`

__asm__(".text\n.syntax unified\n.thumb\n.p2align 2\n.globl go\n.thumb_func\ngo:\n"
        "push.w {r4-r11, lr}\n vpush {d8-d15}\n movw r1, :lower16:saved_sp\n movt r1, :upper16:saved_sp\n mov r0, sp\n str r0, [r1]\n"
        "movw r12, :lower16:in\n movt r12, :upper16:in\n add r1, r12, #64\n vldmia r1!, {d0-d15}\n vldmia r1, {d16-d31}\n"
        "ldr r0, [r12, #52]\n msr apsr_nzcvq, r0\n ldr lr, [r12, #56]\n ldm.w r12, {r0-r12}\n bx lr\n"
        ".thumb_func\ndone:\n push.w {r0-r12, lr}\n mrs r1, apsr\n movw r0, :lower16:out\n movt r0, :upper16:out\n str r1, [r0, #52]\n"
        "add r1, r0, #64\n vstmia r1!, {d0-d15}\n vstmia r1, {d16-d31}\n mov r3, #13\n"
        "1: pop {r2}\n str r2, [r0], #4\n subs r3, #1\n bne 1b\n add sp, #4\n vpop {d8-d15}\n pop.w {r4-r11, pc}\n");

enum { Load = 0, Store = 1, Jumps = 2, Reserved = 4 };  // Jumps: it is not run again. Reserved: a load exclusive comes before
typedef struct {
    const char* name;
    u32 first, first_at, last, last_at, alone, alone_at;
    i32 delta;                // of the address from r0
    u32 size, align, kind;
} Case;

// mnemonic, what follows the condition, operands, delta, size, alignment, kind; TAKE: what comes before the instruction
#define STUBS(id, before, m, s, ops, d, size, align, kind)                                                        \
    __asm__(".text\n.p2align 2\n.thumb_func\n" #id "_first:\n " before " b 1f\n 1:\n" #id "_first_at: " m s " " ops "\n adds r8, #1\n b.w done\n"      \
            ".p2align 2\n.thumb_func\n" #id "_last:\n " before " adds r8, #1\n eor r9, r9, r8\n" #id "_last_at: " m s " " ops "\n b.w done\n"        \
            ".p2align 2\n.thumb_func\n" #id "_alone:\n " before " cmp r8, r8\n it eq\n" #id "_alone_at: " m "eq" s " " ops "\n adds r8, #1\n b.w done\n" \
            ".section .cases,\"dr\"\n.long " #id "_name, " #id "_first, " #id "_first_at, " #id "_last, " #id "_last_at, " #id "_alone, " #id "_alone_at, " \
            #d ", " #size ", " #align ", " #kind "\n.section .rdata,\"dr\"\n" #id "_name: .asciz \"" m s " " ops "\"\n.text\n");
#define L(id, m, s, ops, d, size, align) STUBS(id, "", m, s, ops, d, size, align, 0)
#define S(id, m, s, ops, d, size, align) STUBS(id, "", m, s, ops, d, size, align, 1)
#define J(id, m, s, ops, d, size, align) STUBS(id, "", m, s, ops, d, size, align, 2)
#define X(id, load, m, s, ops, d, size, align) STUBS(id, load " [r0]\n", m, s, ops, d, size, align, 5)

__asm__(".section .cases,\"dr\"\n.globl cases\ncases:\n.text\n");
L(l1, "ldrb", "", "r2, [r0]", 0, 1, 1)
L(l2, "ldrb", ".w", "r2, [r0, #-5]", -5, 1, 1)
L(l3, "ldrb", "", "r2, [r0], #3", 0, 1, 1)
L(l4, "ldrb", "", "r2, [r0, #-3]!", -3, 1, 1)
L(l5, "ldrb", ".w", "r2, [r0, r1, lsl #2]", 12, 1, 1)
L(l6, "ldrsb", "", "r2, [r0, r1]", 3, 1, 1)
L(l7, "ldrsb", ".w", "r2, [r0, #9]", 9, 1, 1)
L(l8, "ldrh", "", "r2, [r0]", 0, 2, 1)
L(l9, "ldrh", "", "r2, [r0], #-6", 0, 2, 1)
L(l10, "ldrh", "", "r2, [r0, #6]!", 6, 2, 1)
L(l11, "ldrsh", ".w", "r2, [r0, r1, lsl #1]", 6, 2, 1)
L(l12, "ldrsh", ".w", "r2, [r0, #2]", 2, 2, 1)
L(l13, "ldr", "", "r2, [r0]", 0, 4, 1)
L(l14, "ldr", "", "r2, [r0, #-4]", -4, 4, 1)
L(l15, "ldr", "", "r2, [r0], #4", 0, 4, 1)
L(l16, "ldr", "", "r2, [r0, #-8]!", -8, 4, 1)
L(l17, "ldr", ".w", "r2, [r0, r1, lsl #3]", 24, 4, 1)
L(l18, "ldr", "", "r0, [r0]", 0, 4, 1)
L(l19, "ldrbt", "", "r2, [r0, #4]", 4, 1, 1)
L(l20, "ldrht", "", "r2, [r0, #4]", 4, 2, 1)
L(l21, "ldrt", "", "r2, [r0, #4]", 4, 4, 1)
L(l22, "ldrsbt", "", "r2, [r0, #4]", 4, 1, 1)
L(l23, "ldrsht", "", "r2, [r0, #4]", 4, 2, 1)
L(l24, "ldrd", "", "r4, r5, [r0]", 0, 8, 4)
L(l25, "ldrd", "", "r4, r5, [r0, #8]!", 8, 8, 4)
L(l26, "ldrd", "", "r4, r5, [r0], #-8", 0, 8, 4)
L(l27, "ldm", "", "r0, {r2, r3, r4, r5}", 0, 16, 4)
L(l28, "ldm", "", "r0!, {r2, r3, r4, r5}", 0, 16, 4)
L(l29, "ldmdb", "", "r0!, {r2, r3, r4, r5, r6, r7}", -24, 24, 4)
L(l30, "ldm", ".w", "r0, {r0, r3, r4}", 0, 12, 4)
J(l31, "ldr", ".w", "r2, [r0]", 0, 4, 1)
L(l32, "ldrex", "", "r2, [r0]", 0, 4, 4)
L(l33, "ldrexb", "", "r2, [r0]", 0, 1, 1)
L(l34, "ldrexh", "", "r2, [r0]", 0, 2, 2)
L(l35, "ldrexd", "", "r2, r3, [r0]", 0, 8, 8)
L(l36, "lda", "", "r2, [r0]", 0, 4, 4)
L(f1, "vldr", "", "s5, [r0]", 0, 4, 4)
L(f2, "vldr", "", "d9, [r0, #8]", 8, 8, 4)
L(f3, "vldmia", "", "r0!, {s4, s5, s6, s7, s8, s9}", 0, 24, 4)
L(f4, "vldmia", "", "r0, {d8, d9, d10, d11}", 0, 32, 4)
L(f5, "vldmdb", "", "r0!, {d16, d17, d18, d19}", -32, 32, 4)
L(v1, "vld1", ".8", "{d8}, [r0]", 0, 8, 1)
L(v2, "vld1", ".16", "{d8, d9}, [r0]!", 0, 16, 2)
L(v3, "vld1", ".32", "{d8, d9, d10}, [r0], r1", 0, 24, 4)
L(v4, "vld1", ".64", "{d8, d9, d10, d11}, [r0]!", 0, 32, 8)
L(v5, "vld2", ".8", "{d8, d9}, [r0]", 0, 16, 1)
L(v6, "vld2", ".16", "{d8, d9, d10, d11}, [r0]!", 0, 32, 2)
L(v7, "vld3", ".16", "{d8, d9, d10}, [r0]!", 0, 24, 2)
L(v8, "vld4", ".32", "{d8, d9, d10, d11}, [r0]!", 0, 32, 4)
L(v9, "vld4", ".8", "{d8, d10, d12, d14}, [r0]", 0, 32, 1)
L(v10, "vld1", ".8", "{d8[3]}, [r0]", 0, 1, 1)
L(v11, "vld1", ".16", "{d8[1]}, [r0]!", 0, 2, 1)
L(v12, "vld1", ".32", "{d8[1]}, [r0], r1", 0, 4, 1)
L(v13, "vld2", ".16", "{d8[1], d9[1]}, [r0]", 0, 4, 2)
L(v14, "vld3", ".8", "{d8[2], d9[2], d10[2]}, [r0]!", 0, 3, 1)
L(v15, "vld4", ".32", "{d8[1], d9[1], d10[1], d11[1]}, [r0]", 0, 16, 4)
L(v16, "vld1", ".32", "{d8[]}, [r0]!", 0, 4, 1)
L(v17, "vld2", ".8", "{d8[], d9[]}, [r0]", 0, 2, 1)
L(v18, "vld3", ".16", "{d8[], d9[], d10[]}, [r0]", 0, 6, 2)
L(v19, "vld4", ".16", "{d8[], d9[], d10[], d11[]}, [r0]!", 0, 8, 2)
S(s1, "strb", "", "r2, [r0]", 0, 1, 1)
S(s2, "strb", "", "r2, [r0, #-3]!", -3, 1, 1)
S(s3, "strb", ".w", "r2, [r0, r1, lsl #2]", 12, 1, 1)
S(s4, "strh", "", "r2, [r0]", 0, 2, 1)
S(s5, "strh", "", "r2, [r0], #-6", 0, 2, 1)
S(s6, "strh", ".w", "r2, [r0, r1, lsl #1]", 6, 2, 1)
S(s7, "str", "", "r2, [r0]", 0, 4, 1)
S(s8, "str", "", "r2, [r0], #4", 0, 4, 1)
S(s9, "str", "", "r2, [r0, #-8]!", -8, 4, 1)
S(s10, "str", ".w", "r2, [r0, r1, lsl #3]", 24, 4, 1)
S(s11, "strbt", "", "r2, [r0, #4]", 4, 1, 1)
S(s12, "strht", "", "r2, [r0, #4]", 4, 2, 1)
S(s13, "strt", "", "r2, [r0, #4]", 4, 4, 1)
S(s14, "strd", "", "r4, r5, [r0]", 0, 8, 4)
S(s15, "strd", "", "r4, r5, [r0, #-8]!", -8, 8, 4)
S(s16, "stm", "", "r0!, {r2, r3, r4, r5}", 0, 16, 4)
S(s17, "stm", ".w", "r0, {r0, r2, r7}", 0, 12, 4)
S(s18, "stmdb", "", "r0!, {r2, r3, r4, r5, r6, r7}", -24, 24, 4)
S(s19, "stl", "", "r2, [r0]", 0, 4, 4)
S(s22, "strex", "", "r3, r2, [r0]", 0, 4, 4)  // nothing is reserved
X(x1, "ldrex r10,", "strex", "", "r3, r2, [r0]", 0, 4, 4)
X(x2, "ldrexb r10,", "strexb", "", "r3, r2, [r0]", 0, 1, 1)
X(x3, "ldrexh r10,", "strexh", "", "r3, r2, [r0]", 0, 2, 2)
X(x4, "ldrexd r10, r11,", "strexd", "", "r3, r4, r5, [r0]", 0, 8, 8)
S(g1, "vstr", "", "s5, [r0]", 0, 4, 4)
S(g2, "vstr", "", "d9, [r0, #8]", 8, 8, 4)
S(g3, "vstmia", "", "r0!, {s4, s5, s6, s7, s8, s9}", 0, 24, 4)
S(g4, "vstmia", "", "r0, {d8, d9, d10, d11}", 0, 32, 4)
S(g5, "vstmdb", "", "r0!, {d16, d17, d18, d19}", -32, 32, 4)
S(w1, "vst1", ".8", "{d8}, [r0]", 0, 8, 1)
S(w2, "vst1", ".16", "{d8, d9}, [r0]!", 0, 16, 2)
S(w3, "vst1", ".32", "{d8, d9, d10}, [r0], r1", 0, 24, 4)
S(w4, "vst1", ".64", "{d8, d9, d10, d11}, [r0]!", 0, 32, 8)
S(w5, "vst2", ".8", "{d8, d9}, [r0]", 0, 16, 1)
S(w6, "vst2", ".16", "{d8, d9, d10, d11}, [r0]!", 0, 32, 2)
S(w7, "vst3", ".16", "{d8, d9, d10}, [r0]!", 0, 24, 2)
S(w8, "vst4", ".32", "{d8, d9, d10, d11}, [r0]!", 0, 32, 4)
S(w9, "vst1", ".8", "{d8[3]}, [r0]", 0, 1, 1)
S(w10, "vst1", ".32", "{d8[1]}, [r0], r1", 0, 4, 1)
S(w11, "vst2", ".16", "{d8[1], d9[1]}, [r0]", 0, 4, 2)
S(w12, "vst3", ".8", "{d8[2], d9[2], d10[2]}, [r0]!", 0, 3, 1)
S(w13, "vst4", ".32", "{d8[1], d9[1], d10[1], d11[1]}, [r0]", 0, 16, 4)
__asm__(".section .cases,\"dr\"\n.long 0\n.text\n");
extern const Case cases[];

// Loads that go somewhere: only the fault, then on behind it.
#define JUMP(id, code) __asm__(".text\n.p2align 2\n.thumb_func\n.globl " #id "\n" #id ":\n adds r8, #1\n eor r9, r9, r8\n.globl " #id "_at\n" #id "_at: " code "\n b.w done\n"); \
    extern char id[], id##_at[];
JUMP(j1, "ldr.w pc, [r0]")
JUMP(j2, "ldm.w r0!, {r4, pc}")
JUMP(j3, "tbb [r0, r1]")
JUMP(j4, "tbh [r0, r1, lsl #1]")

static u8* page;             // three; the one in the middle is the one that fails
static volatile u32 faults;  // how many so far
static Record what;
static Registers seen;
static enum { Again, Behind } then;
static u32 border_before, border_after;  // of the memory on both sides, at the fault

static u32 mix(u32 h, const void* p, u32 n) {
    for (const u8* b = p; n--; ++b) h = (h ^ *b) * 0x01000193;
    return h;
}
static void protect(u32 how) {
    u32 old;
    VirtualProtect(page + 4096, 4096, how, &old);
}

static i32 (*other)(Pointers*);
static i32 handler(Pointers* p) {
    if (other) return other(p);
    if (!faults++) {
        seen = *p->registers;
        seen.pc &= ~1u;
        memcpy(&what, p->record, sizeof what);
        border_before = mix(0x811C9DC5, page + 4096 - 64, 64), border_after = mix(0x811C9DC5, page + 8192, 64);
    }
    if (then == Behind || faults > 3) p->registers->pc += *(u16*)(p->registers->pc & ~1u) >> 11 >= 0x1D ? 4 : 2;
    else if (p->record->code == 0xC0000005) protect(4);
    return -1;
}

static void fill(void) {
    for (u32 i = 4096 - 64; i < 8192 + 64; ++i) {
        if (i == 4096 + 128) i = 8192 - 64;
        page[i] = (u8)(i * 7 + (i >> 8) + 1);
    }
}

static char line[700];
static u32 at_end, wrong;
static void add(const char* s) { while (*s) line[at_end++] = *s++; line[at_end] = 0; }
static void add_hex(u32 v) {
    char t[9]; int n = 8;
    t[8] = 0;
    do t[--n] = "0123456789abcdef"[v & 15]; while (v >>= 4);
    add(t + n);
}

// Runs one of the three, with the address `target`, and adds to the line what came of it.
static void one(char tag, u32 code, u32 at, u32 target, i32 delta, u32 how, int alone, int first, u32 size) {
    protect(4);
    fill();
    const u32 before = mix(0x811C9DC5, page + 4096 - 64, 64), after = mix(0x811C9DC5, page + 8192, 64);
    for (u32 i = 0; i < 13; ++i) in.r[i] = 0x11110000 * (i + 1) + i;
    in.r[0] = target - (u32)delta, in.r[1] = 3, in.r[8] = 0x80;
    for (u32 i = 0; i < 32; ++i) in.d[i] = 0x0123456789ABCDEFull * (2 * i + 3);
    in.flags = 0xA0000000, in.code = code;
    faults = 0;
    protect(how);
    go();
    const u32 r = faults;
    if (how == 1 || how & 0x100) protect(4);
    line[at_end++] = ' ', line[at_end++] = tag, line[at_end] = 0;
    if (r) {
        add(what.code == 0xC0000005 ? what.info[0] == 1 ? " write" : what.info[0] ? " ?" : " read" : what.code == 0x80000001 ? " guard" : what.code == 0x80000002 ? " unaligned" : " OTHER");
        if (what.count >= 2) { i32 rel = (i32)(what.info[1] - (u32)(page + 4096)); add(rel < 0 ? "-" : "+"); add_hex((u32)(rel < 0 ? -rel : rel)); }
        // everything as before the instruction
        u32 bad = 0;
        Set e = in;
        u32 flags = 0xA0000000;
        if (!first) flags = alone ? 0x60000000 : 0;
        if (!first && !alone) e.r[8] += 1, e.r[9] ^= e.r[8];
        for (u32 i = 0; i < 13; ++i) if (seen.r[i] != e.r[i] && !(in.pad && (i == 10 || i == 11))) bad |= 1u << i;
        if (seen.sp != saved_sp) bad |= 1u << 13;
        if (seen.lr != code) bad |= 1u << 14;
        if (seen.pc != (at & ~1u) || what.address != seen.pc) bad |= 1u << 15;
        if ((seen.cpsr & 0xF8000000) != flags || !(seen.cpsr & 0x20) || (seen.cpsr & 0x0600FC00) != (alone ? 0x800 : 0)) bad |= 1u << 16;
        for (u32 i = 0; i < 32; ++i) if (seen.d[i] != e.d[i]) bad |= 1u << 17;
        // A load of several registers that is broken off leaves the registers it loads unknown, never its base.
        if (what.info[0] == 0 && (size > 4 || bad == 1u << 17) && bad && !(bad & ~0x200FCu)) bad = 0, add(" partly");
        if (bad) ++wrong, add(" WRONG "), add_hex(bad), add(" cpsr "), add_hex(seen.cpsr);
        if (border_before != before) add(" written before");
        if (border_after != after) add(" written behind");
        if (r != 1) add(" times "), add_hex(r);
        // the whole of it, to compare one translator with another
        for (u32 i = 0; i < 13; ++i) if (seen.r[i] - (u32)page < 3 * 4096) seen.r[i] -= (u32)page;
        add(" "), add_hex(mix(mix(mix(0x811C9DC5, seen.r, 52), &seen.cpsr, 4), seen.d, 256));
    } else add(" none");
    // and what the program goes on with. The address differs from start to start, so it counts from the page.
    out.r[0] -= (u32)page;
    for (u32 i = 1; i < 13; ++i) if (out.r[i] - (u32)page < 3 * 4096) out.r[i] -= (u32)page;
    out.code = 0, out.pad = 0;
    u32 h = mix(mix(0x811C9DC5, out.r, 56), out.d, 256);
    protect(4);
    for (u32 i = 4096 - 64; i < 8192 + 64; i += 4) {  // a base register that has been stored is an address as well
        if (i == 4096 + 128) i = 8192 - 64;
        u32 v = *(u32*)(page + i);
        if (v - (u32)page < 3 * 4096) v -= (u32)page;
        h = mix(h, &v, 4);
    }
    add(" ");
    add_hex(h);
}

static void one_case(const Case* c) {
    static const char* const where[] = {"first", "last", "alone"};
    say("%s\n", c->name);
    const u32 half = c->size / 2 & ~(c->align - 1), cut = half ? half : c->align, bad = (u32)page + 4096;
    for (u32 w = 0; w < 3; ++w) {
        const u32 code = (&c->first)[2 * w] | 1, at = (&c->first)[2 * w + 1];
        at_end = 0;
        in.pad = c->kind & Reserved;
        then = c->kind & Jumps ? Behind : Again;
        if (!(c->kind & Reserved)) {
            one('i', code, at, bad + 64, c->delta, 1, w == 2, !w, c->size);
            if (c->size > c->align) {
                one('<', code, at, bad - cut, c->delta, 1, w == 2, !w, c->size);
                one('>', code, at, bad + 4096 - cut, c->delta, 1, w == 2, !w, c->size);
            }
            one('g', code, at, bad + 64, c->delta, 0x104, w == 2, !w, c->size);
        }
        if (c->kind & Store) one('r', code, at, bad + 64, c->delta, 2, w == 2, !w, c->size);
        then = Behind;
        one('u', code, at, bad + 65, c->delta, 4, w == 2, !w, c->size);
        in.pad = 0;
        say("  %s:%s\n", where[w], line);
    }
}

// ---- __try, by hand: clang has none for ARM ----

volatile u32 order;  // what ran, a digit each
static u32 answer, told, told_at;
u32 seh_filter(Pointers* p, u32 frame) {
    order = order * 16 + 1, told = p->record->code, told_at = p->record->info[1];
    return answer;
}
void seh_finally(u32 abnormal, u32 frame) { order = order * 16 + (abnormal ? 2 : 3); }
u32 seh_access(void* at, u32 value);
__asm__(".text\n.p2align 2\n.globl seh_access\n.def seh_access\n.type 32\n.scl 2\n.endef\n.thumb_func\nseh_access:\n.seh_proc seh_access\n"
        "push.w {r4-r11, lr}\n.seh_save_regs_w {r4-r11, lr}\n sub sp, #12\n.seh_stackalloc 12\n.seh_endprologue\n mov r4, #1\n"
        "seh_in:\n cbz r1, 1f\n str r1, [r0]\n b 2f\n 1: ldrd r5, r6, [r0]\n 2: add r4, #1\nseh_end:\n mov r0, #0\n mov r1, #0\n bl seh_finally\n add r4, #16\n"
        "seh_after:\n mov r0, r4\n"
        ".seh_startepilogue\n add sp, #12\n.seh_stackalloc 12\n pop.w {r4-r11, pc}\n.seh_save_regs_w {r4-r11, pc}\n.seh_endepilogue\n"
        ".seh_handler __C_specific_handler, %except, %unwind\n.seh_handlerdata\n.long 2\n.rva seh_in, seh_end, seh_finally\n.long 0\n"
        ".rva seh_in, seh_end, seh_filter, seh_after\n.text\n.seh_endproc\n");

static void seh(const char* name, void* at, u32 value, u32 says) {
    answer = says, order = told = told_at = 0, faults = 0;
    u32 r = seh_access(at, value);
    say("%s: returned %x, ran %x, told %x at +%x\n", name, r, order, told, told_at - (u32)page);
}

// ---- several threads, each with a translator of its own ----

typedef struct { u8* bad; u32 id, count, wrong, expected; } Worker;
static Worker workers[4];
static i32 workers_handler(Pointers* p) {
    u32 id = GetCurrentThreadId();
    for (Worker* w = workers; w < workers + 4; ++w) {
        if (w->id != id) continue;
        ++w->count;
        if (p->record->code != 0xC0000005 || p->record->info[1] != w->expected || p->registers->r[0] != w->expected || p->registers->r[3] != ~w->expected) ++w->wrong;
        p->registers->pc += *(u16*)(p->registers->pc & ~1u) >> 11 >= 0x1D ? 4 : 2;
    }
    return -1;
}
__attribute__((naked, noinline)) static void read_there(u32 at) { __asm__("mvn r3, r0\n ldrh r2, [r0]\n bx lr\n"); }
__attribute__((naked, noinline)) static void write_there(u32 at) { __asm__("mvn r3, r0\n cmp r0, #0\n it ne\n strbne r2, [r0]\n bx lr\n"); }
static u32 work(void* argument) {
    Worker* w = argument;
    w->id = GetCurrentThreadId();
    for (u32 i = 0; i < 1500; ++i) {
        w->expected = (u32)w->bad + i * 2;
        (i & 1 ? read_there : write_there)(w->expected);
    }
    return 0;
}

void start(void) {
    AddVectoredExceptionHandler(1, handler);
    page = VirtualAlloc((void*)0x20000000, 3 * 4096, 0x3000, 4);  // always there: some of the sums hold the address
    if (!page) {
        say("0x20000000 is taken\n");
        ExitProcess(1);
    }
    say("i inside, < into the page, > out of it, g guard page, r read only, u not aligned; then what the program goes on with\n");
    for (const Case* c = cases; c->name; ++c) one_case(c);

    static char* const jumps[][2] = {{j1, j1_at}, {j2, j2_at}, {j3, j3_at}, {j4, j4_at}};
    static const char* const names[] = {"ldr pc", "ldm with pc", "tbb", "tbh"};
    for (u32 i = 0; i < 4; ++i) {
        at_end = 0, then = Behind;
        one('i', (u32)jumps[i][0] | 1, (u32)jumps[i][1], (u32)page + 4096 + 64, i < 2 ? 0 : i == 2 ? 3 : 6, 1, 0, 0, 4);
        say("%s:%s\n", names[i], line);
    }
    say("registers, flags or address wrong: %d\n", wrong);

    // The vectored handler lets these pass.
    extern i32 passes(Pointers*);
    other = passes;
    u8* bad = page + 4096;
    protect(1);
    seh("__except, a read", bad + 8, 0, 1);
    seh("__except, a write", bad + 16, 5, 1);
    seh("__except, across the border", bad - 4, 0, 1);
    seh("no fault", page, 0, 1);
    u32 old;
    VirtualProtect(bad, 4096, 0x104, &old);
    seh("a guard page", bad + 32, 6, 1);
    seh("and then none", bad + 32, 6, 1);
    VirtualProtect(bad, 4096, 0x104, &old);
    seh("a guard page, on after it", bad + 40, 7, (u32)-1);
    say("written %d\n", *(u32*)(bad + 40));

    // Code that is written, used and written again: the fault is where the new code has it.
    u16* made = VirtualAlloc(0, 4096, 0x3000, 0x40);
    other = 0, then = Behind;
    protect(1);
    u32 good = 0;
    for (u32 i = 0; i < 300; ++i) {
        u32 n = i % 40;
        for (u32 k = 0; k < n; ++k) made[k] = 0x3101;         // adds r1, #1
        made[n] = i & 1 ? 0x6802 : 0x6002, made[n + 1] = 0x4770;  // ldr or str r2, [r0]; bx lr
        FlushInstructionCache((HANDLE)-1, made, 4096);
        faults = 0;
        ((void (*)(void*, u32))((u32)made | 1))(bad + 4 * n, 0);
        if (faults == 1 && seen.pc == (u32)(made + n) && seen.r[1] == n && what.info[1] == (u32)bad + 4 * n && what.info[0] == !(i & 1)) ++good;
    }
    say("code that changes: %d of 300 right\n", good);

    HANDLE t[4];
    other = workers_handler;
    for (u32 i = 0; i < 4; ++i) {
        workers[i].bad = VirtualAlloc(0, 4096, 0x2000, 1);
        t[i] = CreateThread(0, 0, work, &workers[i], 0, 0);
    }
    for (u32 i = 0; i < 4; ++i) WaitForSingleObject(t[i], 20000);
    for (u32 i = 0; i < 4; ++i) say("thread %d: %d faults, %d wrong\n", i, workers[i].count, workers[i].wrong);
    say("end\n");
    ExitProcess(0);
}
i32 passes(Pointers* p) { return 0; }
