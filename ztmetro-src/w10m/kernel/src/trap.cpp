#include <algorithm>
#include <asm/sigcontext.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cstdio>
#include <string>
#include <semaphore.h>
#include <vector>
#include <unordered_map>

#include "boot.hpp"
#include "calls.hpp"
#include "debug.hpp"
#include "console.hpp"
#include "image.hpp"
#include "spawn.hpp"
#include "ke.hpp"
#include "dcomp/driver.hpp"
#include "log.hpp"
#include "nt/keywatch.hpp"
#include "syscall.hpp"
#include "vm.hpp"
#include "wow/wow.hpp"
#include "win32k/session.hpp"

extern "C" [[noreturn]] void pn_enter(const uint64_t* regs);

namespace pn {

thread_local Thread* t_self = nullptr;
NtdllEntry g_ntdll;

static std::shared_ptr<Process> g_process = std::make_shared<Process>();
Process& process() { return *g_process; }
std::shared_ptr<Process> process_ref() { return g_process; }

static std::vector<std::pair<u64, u64>> g_host_text;  // executable host ranges

static bool host_pc(u64 pc) {
    for (auto& [a, b] : g_host_text)
        if (pc >= a && pc < b) return true;
    return false;
}

// ---- register state -------------------------------------------------------------------

static fpsimd_context* fpsimd_of(ucontext_t* uc) {
    auto* p = reinterpret_cast<u8*>(uc->uc_mcontext.__reserved);
    auto* end = p + sizeof(uc->uc_mcontext.__reserved);
    while (p + sizeof(_aarch64_ctx) <= end) {
        auto* h = reinterpret_cast<_aarch64_ctx*>(p);
        if (!h->magic || !h->size) return nullptr;
        if (h->magic == FPSIMD_MAGIC) return reinterpret_cast<fpsimd_context*>(h);
        p += h->size;
    }
    return nullptr;
}

static u64 fault_esr(ucontext_t* uc) {
    auto* p = reinterpret_cast<u8*>(uc->uc_mcontext.__reserved);
    auto* end = p + sizeof(uc->uc_mcontext.__reserved);
    while (p + sizeof(_aarch64_ctx) <= end) {
        auto* h = reinterpret_cast<_aarch64_ctx*>(p);
        if (!h->magic || !h->size) return 0;
        if (h->magic == ESR_MAGIC) return reinterpret_cast<esr_context*>(h)->esr;
        p += h->size;
    }
    return 0;
}

void context_from_uc(const ucontext_t* ucc, Context& c) {
    auto* uc = const_cast<ucontext_t*>(ucc);
    std::memset(&c, 0, sizeof(c));
    c.ContextFlags = CONTEXT_FULL;
    c.Cpsr = static_cast<u32>(uc->uc_mcontext.pstate);
    for (int i = 0; i < 31; ++i) c.X[i] = uc->uc_mcontext.regs[i];
    c.Sp = uc->uc_mcontext.sp;
    c.Pc = uc->uc_mcontext.pc;
    if (auto* f = fpsimd_of(uc)) {
        std::memcpy(c.V, f->vregs, sizeof(c.V));
        c.Fpcr = f->fpcr;
        c.Fpsr = f->fpsr;
    }
}

void context_to_uc(const Context& c, ucontext_t* uc) {
    u32 fl = c.ContextFlags;
    if ((fl & CONTEXT_INTEGER) == CONTEXT_INTEGER)
        for (int i = 0; i < 29; ++i) uc->uc_mcontext.regs[i] = c.X[i];
    if ((fl & CONTEXT_CONTROL) == CONTEXT_CONTROL) {
        uc->uc_mcontext.regs[29] = c.X[29];
        uc->uc_mcontext.regs[30] = c.X[30];
        uc->uc_mcontext.sp = c.Sp;
        uc->uc_mcontext.pc = c.Pc;
        // Only the condition flags come from user mode.
        uc->uc_mcontext.pstate = (uc->uc_mcontext.pstate & ~0xF0000000ull) | (c.Cpsr & 0xF0000000u);
    }
    if ((fl & CONTEXT_FLOATING_POINT) == CONTEXT_FLOATING_POINT) {
        if (auto* f = fpsimd_of(uc)) {
            std::memcpy(f->vregs, c.V, sizeof(c.V));
            f->fpcr = c.Fpcr;
            f->fpsr = c.Fpsr;
        }
    }
}

// ---- host x18 -----------------------------------------------------------------------------

// Windows keeps the TEB in x18. The kernel is built with x18 reserved, but libc may be
// built with a shadow call stack that uses it, so host code entered from Windows code
// gets its own x18 area. The signal return restores the Windows value.
static thread_local u64 t_fallback_scs[256];
#define ENTER_HOST()                                                          \
    do {                                                                      \
        u64* scs_ = t_self ? t_self->host_scs : t_fallback_scs;               \
        asm volatile("mov x18, %0" ::"r"(scs_) : "memory");                   \
    } while (0)

// ---- exceptions ---------------------------------------------------------------------------

void raise_exception(ucontext_t* uc, const ExceptionRecord& rec, const Context* at) {
    Context ctx;
    if (at) ctx = *at;
    else context_from_uc(uc, ctx);
    u64 sp = align_down(ctx.Sp - 0x450, 16);
    if (!AddressSpace::get().writable(sp, 0x450)) {
        logf("[exception] %08x at %llx: no room on the stack, terminating", rec.ExceptionCode,
             (unsigned long long)rec.ExceptionAddress);
        dcomp::describe_fault(uc);  // there the stack is the kernel's
        exit_process(rec.ExceptionCode);
    }
    std::memcpy(gp<void>(sp), &ctx, sizeof(ctx));
    u64 after = sp + sizeof(ctx);
    if (!windows_mobile()) {  // there it finds the way back in the context alone
        *gp<u64>(after) = ctx.Sp;  // machine frame
        *gp<u64>(after + 8) = ctx.Pc;
        after += 0x20;
    }
    std::memcpy(gp<void>(after), &rec, sizeof(rec));
    uc->uc_mcontext.sp = sp;
    uc->uc_mcontext.pc = g_ntdll.KiUserExceptionDispatcher;
}

bool deliver_apc(ucontext_t* uc, u32 status_for_x0) {
    Thread* th = t_self;
    if (!th) return false;
    {
        std::lock_guard lk(wait_mutex());
        if (th->apcs.empty()) return false;  // only this thread takes them out
    }
    const bool elsewhere = leave_frame(uc);
    Apc apc;
    {
        std::lock_guard lk(wait_mutex());
        apc = th->apcs.front();
        th->apcs.pop_front();
    }
    Context ctx;
    context_from_uc(uc, ctx);
    if (!elsewhere) ctx.X[0] = status_for_x0;
    // The routine and its arguments, and for NtContinueEx a KCONTINUE_ARGUMENT. Before that existed the context
    // came right after the arguments.
    const u64 head = windows_mobile() ? 0x20 : 0x30;
    u64 sp = align_down(ctx.Sp - (head + sizeof(Context)), 16);
    std::memset(gp<void>(sp), 0, head);
    *gp<u64>(sp + 0x00) = apc.routine;
    *gp<u64>(sp + 0x08) = apc.arg1;
    *gp<u64>(sp + 0x10) = apc.arg2;
    *gp<u64>(sp + 0x18) = apc.arg3;
    if (!windows_mobile()) *gp<u32>(sp + 0x20) = 1;  // the context resumes with alerts tested again
    std::memcpy(gp<void>(sp + head), &ctx, sizeof(ctx));
    uc->uc_mcontext.sp = sp;
    uc->uc_mcontext.pc = g_ntdll.KiUserApcDispatcher;
    return true;
}

static void dump_and_die(const char* what, siginfo_t* si, ucontext_t* uc) {
    auto& m = uc->uc_mcontext;
    logf("[crash] %s in %s code: addr=%llx pc=%llx lr=%llx sp=%llx x18=%llx", what,
         host_pc(m.pc) ? "kernel" : "Windows", (unsigned long long)si->si_addr, (unsigned long long)m.pc,
         (unsigned long long)m.regs[30], (unsigned long long)m.sp, (unsigned long long)m.regs[18]);
    for (int i = 0; i < 30; i += 4)
        logf("  x%-2d %016llx %016llx %016llx %016llx", i, (unsigned long long)m.regs[i],
             (unsigned long long)m.regs[i + 1], (unsigned long long)(i + 2 < 31 ? m.regs[i + 2] : 0),
             (unsigned long long)(i + 3 < 31 ? m.regs[i + 3] : 0));
    dcomp::describe_fault(uc);
    _exit(128 + si->si_signo);
}

// The program's functions, by their frame records.
static void log_callers(ucontext_t* uc) {
    const u64 mask = AddressSpace::get().limit() - 1;
    u64 fp = uc->uc_mcontext.regs[29];
    std::string bt;
    for (int k = 0; k < 32 && fp && AddressSpace::get().readable(fp, 16); ++k) {
        char b[24];
        std::snprintf(b, sizeof(b), " %llx", (unsigned long long)(*gp<u64>(fp + 8) & mask));
        bt += b;
        fp = *gp<u64>(fp);
    }
    logf("  backtrace: lr=%llx%s", (unsigned long long)(uc->uc_mcontext.regs[30] & mask), bt.c_str());
}

void dump_state(ucontext_t* uc, u64 addr) {
    MemInfo mi;
    if (addr && AddressSpace::get().query(addr, mi))
        logf("  memory at %llx: base %llx alloc %llx size %llx state %x protect %x type %x",
             (unsigned long long)addr, (unsigned long long)mi.BaseAddress,
             (unsigned long long)mi.AllocationBase, (unsigned long long)mi.RegionSize, mi.State,
             mi.Protect, mi.Type);
    auto& m = uc->uc_mcontext;
    log_callers(uc);
    for (int r = 0; r < 31; r += 4)
        logf("  x%-2d %016llx %016llx %016llx %016llx", r, (unsigned long long)m.regs[r],
             (unsigned long long)m.regs[r + 1], (unsigned long long)(r + 2 < 31 ? m.regs[r + 2] : 0),
             (unsigned long long)(r + 3 < 31 ? m.regs[r + 3] : 0));
    // At -vv, the memory x0, x1, x19 and x20 point at (often the object being worked on).
    if (g_verbose >= 2)
        for (int n : {0, 1, 19, 20}) {
            if (!AddressSpace::get().readable(m.regs[n], 0x100)) continue;
            for (u64 o = 0; o < (n == 19 ? 0x100 : 0x40); o += 0x20) {
                const u32* q = gp<u32>(m.regs[n] + o);
                logf("  [x%d+%02llx] %08x %08x %08x %08x %08x %08x %08x %08x", n, (unsigned long long)o, q[0], q[1], q[2],
                     q[3], q[4], q[5], q[6], q[7]);
            }
        }
}

// Windows lets user mode read a few system registers Linux keeps to the kernel. MRS is
// 1101 0101 0011 op0(1) op1(3) CRn(4) CRm(4) op2(3) Rt(5).
static bool emulate_sysreg(ucontext_t* uc) {
    u64 pc = uc->uc_mcontext.pc;
    if (!AddressSpace::get().readable(pc, 4)) return false;
    u32 insn = *gp<u32>(pc);
    if ((insn & 0xFFF00000) != 0xD5300000) return false;  // MRS
    u32 sysreg = (insn >> 5) & 0x7FFF;  // op0:op1:CRn:CRm:op2 without the top op0 bit
    u32 rt = insn & 0x1F;
    u64 value;
    switch (sysreg) {
        case 0x5CE8:  // PMCCNTR_EL0 (S3_3_C9_C13_0): the cycle counter; the virtual count stands in
            asm volatile("mrs %0, cntvct_el0" : "=r"(value));
            break;
        case 0x5CF0:  // PMUSERENR_EL0 (S3_3_C9_C14_0)
        case 0x5CE9:  // PMXEVTYPER_EL0
        case 0x5CEA:  // PMXEVCNTR_EL0
            value = 0;
            break;
        default:
            return false;
    }
    if (rt != 31) uc->uc_mcontext.regs[rt] = value;
    uc->uc_mcontext.pc = pc + 4;
    return true;
}

// A stack that was not committed whole, a fiber's for one, has guard pages below what is in use. The first touch
// commits new ones further down. The TEB knows the stack, also that of a fiber.
template <class Address>
static Growth grow_stack(u64 addr, u64 top, u64 lowest, u32 guaranteed, Address& limit);

Growth grow_stack(u64 addr) {
    if (!t_self || !t_self->teb) return Growth::None;
    const u64 teb = t_self->teb;
    if (wow::active()) {
        const u64 t = wow::teb_of(*t_self);
        const Growth g = grow_stack(addr, *gp<u32>(t + wow::teb32::StackBase), *gp<u32>(t + wow::teb32::DeallocationStack),
                                    *gp<u32>(t + wow::teb32::GuaranteedStackBytes), *gp<u32>(t + wow::teb32::StackLimit));
        if (g != Growth::None) return g;
    }
    return grow_stack(addr, *gp<u64>(teb + 8), *gp<u64>(teb + 0x1478), *gp<u32>(teb + 0x1748), *gp<u64>(teb + 0x10));
}

template <class Address>
static Growth grow_stack(u64 addr, u64 top, u64 lowest, u32 guaranteed, Address& limit) {
    const u64 page = align_down(addr, 4096);
    lowest = align_down(lowest, 4096);
    auto& as = AddressSpace::get();
    if (addr < lowest || addr >= top || !as.clear_guard(page)) return Growth::None;
    for (u64 p = page + 4096; p < limit; p += 4096) as.clear_guard(p);  // those that were skipped
    // Three pages, or what the program wants to have left when the stack is used up (SetThreadStackGuarantee).
    u64 guard = align_up(guaranteed, 4096);
    guard = std::max<u64>(guard ? guard + 4096 : 0, 3 * 4096);
    if (u64 base = page - guard, size = guard; page > lowest + guard && nt_success(as.allocate(base, size, MEM_COMMIT, PAGE_READWRITE | PAGE_GUARD))) {
        limit = static_cast<Address>(page);
        return Growth::Done;
    }
    // Used up. The handler gets all but the lowest page.
    PN_INFO("[vm] stack %llx..%llx of thread %d is used up at %llx, guard %llx", (unsigned long long)lowest, (unsigned long long)top, gettid(),
            (unsigned long long)addr, (unsigned long long)guard);
    u64 base = lowest + 4096, size = guard;
    as.allocate(base, size, MEM_COMMIT, PAGE_READWRITE);
    limit = static_cast<Address>(base);
    return Growth::Overflow;
}

// To take the first entry off a lock-free list, ntdll.dll reads that entry while another thread may have taken it already
// and given its memory back. Windows knows the one instruction that does so, and begins again after a fault there. The
// same address more than 0x400 times is no such race, but an error of the program (ntoskrnl.exe 15254, 0x194314).
static bool pop_again(ucontext_t* uc, u64 addr) {
    Thread* th = t_self;
    if (!th || !g_ntdll.ExpInterlockedPopEntrySListFault || uc->uc_mcontext.pc != g_ntdll.ExpInterlockedPopEntrySListFault) return false;
    if (th->pop_fault != addr) {
        th->pop_fault = addr;
        th->pop_faults = 0;
    } else if (th->pop_faults++ > 0x400) {
        th->pop_faults = 0;
        return false;
    }
    uc->uc_mcontext.pc = g_ntdll.ExpInterlockedPopEntrySListResume;
    return true;
}

static void on_fault(int sig, siginfo_t* si, void* ucv) {
    ENTER_HOST();
    auto* uc = static_cast<ucontext_t*>(ucv);
    u64 pc = uc->uc_mcontext.pc;
    if (dcomp::fault(sig, si, uc)) return;
    u64 addr = reinterpret_cast<u64>(si->si_addr);
    Growth growth = sig == SIGSEGV ? grow_stack(addr) : Growth::None;  // also when a service of ours writes there
    if (growth == Growth::Done) return;
    const bool reads_code = wow::active() && wow::in_guest_access(pc);
    if ((host_pc(pc) && !reads_code) || !g_ntdll.KiUserExceptionDispatcher) dump_and_die(strsignal(sig), si, uc);
    if (sig == SIGILL && emulate_sysreg(uc)) return;

    ExceptionRecord rec{};
    rec.ExceptionAddress = pc;
    switch (sig) {
        case SIGSEGV:
        case SIGBUS: {
            if (growth == Growth::Overflow) {
                rec.ExceptionCode = st::STACK_OVERFLOW;
            } else if (sig == SIGSEGV && AddressSpace::get().clear_guard(addr)) {
                rec.ExceptionCode = st::GUARD_PAGE_VIOLATION;
            } else if (sig == SIGBUS && si->si_code == BUS_ADRALN) {
                rec.ExceptionCode = st::DATATYPE_MISALIGNMENT;
            } else {
                rec.ExceptionCode = st::ACCESS_VIOLATION;
                if (pop_again(uc, addr)) return;
            }
            u64 esr = fault_esr(uc);
            u64 kind = addr == pc ? 8 : ((esr >> 6) & 1);  // execute, write, read
            rec.NumberParameters = 2;
            if (sig == SIGBUS && si->si_code != BUS_ADRALN && growth != Growth::Overflow) {
                // The page of a file: the disk is full, or cannot be read, or the file has become shorter.
                rec.ExceptionCode = st::IN_PAGE_ERROR;
                rec.NumberParameters = 3;
                rec.ExceptionInformation[2] = kind == 1 ? 0xC000007F : 0xC0000011;  // DISK_FULL, END_OF_FILE
            }
            rec.ExceptionInformation[0] = kind;
            rec.ExceptionInformation[1] = addr;
            if (g_verbose >= 1) {
                char line[80];
                std::snprintf(line, sizeof line, "access violation (%s %llx) at pc=%llx", kind == 1 ? "write" : kind == 8 ? "execute" : "read",
                              (unsigned long long)addr, (unsigned long long)pc);
                if (wow::active()) logf("[exception] %s", line);  // in translated code: engine.cpp says where
                else log_exception(line + place_of(pc));
            }
            // A call through a null pointer: who called is known only now, a program that catches it ends elsewhere.
            if (g_verbose >= 2 || pc < 0x10000) dump_state(uc, addr);
            break;
        }
        case SIGILL:
            rec.ExceptionCode = st::ILLEGAL_INSTRUCTION;
            break;
        case SIGFPE:
            rec.ExceptionCode = st::INTEGER_DIVIDE_BY_ZERO;
            break;
        case SIGTRAP: {
            if (debug_breakpoint(uc)) return;
            u32 insn = *gp<u32>(pc);
            u32 imm = (insn & 0xFFE0001F) == 0xD4200000 ? (insn >> 5) & 0xFFFF : 0;
            if (imm == 0xF003) {  // __fastfail(code in x0)
                logf("[fastfail] code %llu at pc=%llx on thread %d", (unsigned long long)uc->uc_mcontext.regs[0],
                     (unsigned long long)pc, (int)gettid());
                dump_state(uc, 0);
                exit_process(0xC0000409);
            }
            if (imm == 0xF002) {  // a service of the debugger, a breakpoint after it: x16 1 prints (text x0, bytes w1)
                auto& r = uc->uc_mcontext.regs;
                if (r[16] == 1) {
                    std::string text(gp<const char>(r[0]), r[1] & 0xFFFF);
                    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
                    logf("[debug] %s", text.c_str());
                }
                r[0] = 0;
                uc->uc_mcontext.pc += 8;
                return;
            }
            if (imm == 0xF004) {
                rec.ExceptionCode = st::INTEGER_DIVIDE_BY_ZERO;
                uc->uc_mcontext.pc += 4;
            } else if (imm == 0xF001) {
                rec.ExceptionCode = 0xC0000420;  // STATUS_ASSERTION_FAILURE
            } else {
                rec.ExceptionCode = st::BREAKPOINT;
                rec.NumberParameters = 1;
            }
            if (g_verbose >= 1) logf("[exception] brk #0x%x at pc=%llx", imm, (unsigned long long)pc);
            break;
        }
    }
    if (wow::active() && wow::fault(uc, rec)) return;
    raise_exception(uc, rec);
}

// ---- user-mode callbacks ------------------------------------------------------------------

struct Thread::Callout {
    sigjmp_buf back;
    std::vector<u8> out;
    NTSTATUS status = 0;
};

constexpr size_t kAltStack = 512 * 1024;

static void set_signal_stack(void* p) {
    stack_t ss{};
    ss.ss_sp = p;
    ss.ss_size = kAltStack;
#ifndef SS_AUTODISARM
#define SS_AUTODISARM (1U << 31)
#endif
    ss.ss_flags = SS_AUTODISARM;
    if (sigaltstack(&ss, nullptr) != 0) fatal("sigaltstack: %s", strerror(errno));
}

namespace {
// While the program runs in the middle of a call: without the user lock, and it is in its program for as long.
struct OutOfCall {
    explicit OutOfCall(Call& c) : th(c.th), call(th->in_call.load()), locked(win32k::user_unlock_all()) {
        if (leave_frame(c.uc)) c.replaced = true;  // it has another x0 to go on with
        doing = call_leaves();
    }
    ~OutOfCall() {
        call_returns(doing);
        th->in_call.store(call);
        win32k::user_relock(locked);
    }
    OutOfCall(const OutOfCall&) = delete;
    Thread* th;
    ucontext_t* call;
    u32 locked, doing;
};
}  // namespace

NTSTATUS user_callback(Call& c, u32 api, const void* in, u32 len, std::vector<u8>* out) {
    Thread* th = c.th;
    if (!th || !g_ntdll.KiUserCallbackDispatcher) return st::NOT_SUPPORTED;
    OutOfCall outside(c);
    if (th->ending) return st::THREAD_IS_TERMINATING;
    size_t depth = th->callouts.size();
    if (depth >= 64) return st::STACK_OVERFLOW;
    // Signals land on the stack for the next depth while the callback runs. The handler
    // that is running now was entered with its stack disarmed (SS_AUTODISARM), which is
    // what lets us register another; its sigreturn brings its own back.
    while (th->callout_stacks.size() <= depth) {
        void* p = mmap(nullptr, kAltStack, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) return st::NO_MEMORY;
        th->callout_stacks.push_back(p);
    }
    u64 sp = align_down(c.sp() - 0x100 - align_up(len, 16), 16);
    if (!AddressSpace::get().writable(sp, 0x100 + len)) return st::STACK_OVERFLOW;
    u64 buf = sp + 0x30;
    if (len) std::memcpy(gp<void>(buf), in, len);
    *gp<u64>(sp) = buf;      // KiUserCallbackDispatcher reads InputBuffer, InputLength, ApiNumber
    *gp<u32>(sp + 8) = len;
    *gp<u32>(sp + 12) = api;
    // and its unwind data says that where the thread was follows: exceptions and stack traces go on from there.
    *gp<u64>(sp + 0x18) = c.x(30);
    *gp<u64>(sp + 0x20) = c.sp();
    *gp<u64>(sp + 0x28) = c.uc->uc_mcontext.pc;

    Thread::Callout co;
    th->callouts.push_back(&co);
    if (sigsetjmp(co.back, 1) == 0) {
        set_signal_stack(th->callout_stacks[depth]);
        u64 regs[33] = {};
        regs[18] = th->teb;
        regs[29] = c.x(29);
        regs[31] = sp;
        regs[32] = g_ntdll.KiUserCallbackDispatcher;
        pn_enter(regs);
    }
    ENTER_HOST();
    th->callouts.pop_back();
    if (out) *out = std::move(co.out);
    return co.status;
}

// The return address of a guest_call: hands x0 back through NtCallbackReturn.
static u64 guest_return_stub() {
    static u64 stub = [] {
        u64 svc = pe_export(g_ntdll.base, "NtCallbackReturn");
        if (!svc) fatal("ntdll has no NtCallbackReturn");
        u64 base = 0, size = kPage;
        auto& as = AddressSpace::get();
        if (!nt_success(as.allocate(base, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)))
            fatal("no memory for the guest call stub");
        u32* p = gp<u32>(base);
        p[0] = 0xF81F0FE0;  // str x0, [sp, #-16]!
        p[1] = 0x910003E0;  // mov x0, sp
        p[2] = 0xD2800101;  // mov x1, #8
        p[3] = 0xD2800002;  // mov x2, #0
        p[4] = *gp<u32>(svc);  // svc #NtCallbackReturn
        p[5] = 0xD4200000;  // brk #0
        u32 old = 0;
        as.protect(base, size, PAGE_EXECUTE_READ, old);
        __builtin___clear_cache(gp<char>(base), gp<char>(base + 24));
        return base;
    }();
    return stub;
}

u64 guest_call(Call& c, u64 fn, std::initializer_list<u64> args) {
    Thread* th = c.th;
    if (!th || !fn) return 0;
    OutOfCall outside(c);
    if (th->ending) return 0;
    size_t depth = th->callouts.size();
    if (depth >= 64) return 0;
    while (th->callout_stacks.size() <= depth) {
        void* p = mmap(nullptr, kAltStack, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) return 0;
        th->callout_stacks.push_back(p);
    }
    u64 sp = align_down(c.sp() - 0x100, 16);
    u64 ret = guest_return_stub();
    Thread::Callout co;
    th->callouts.push_back(&co);
    if (sigsetjmp(co.back, 1) == 0) {
        set_signal_stack(th->callout_stacks[depth]);
        u64 regs[33] = {};
        int i = 0;
        for (u64 a : args) if (i < 8) regs[i++] = a;
        regs[18] = th->teb;
        regs[29] = c.x(29);
        regs[30] = ret;
        regs[31] = sp;
        regs[32] = fn;
        pn_enter(regs);
    }
    ENTER_HOST();
    th->callouts.pop_back();
    u64 r = 0;
    if (co.out.size() >= 8) std::memcpy(&r, co.out.data(), 8);
    return r;
}

NTSYS(NtCallbackReturn) {
    Thread* th = c.th;
    if (!th || th->callouts.empty()) return st::NO_CALLBACK_ACTIVE;
    if (leave_frame(c.uc)) {
        c.replaced = true;
        return st::SUCCESS;
    }
    Thread::Callout* co = th->callouts.back();
    u64 p = c.arg(0);
    u32 n = c.arg32(1);
    co->status = static_cast<NTSTATUS>(c.arg32(2));
    if (p && n && AddressSpace::get().readable(p, n)) co->out.assign(gp<u8>(p), gp<u8>(p) + n);
    siglongjmp(co->back, 1);
}

extern "C" char __executable_start, _etext;

// Where this thread is: in the kernel's own code as offsets for llvm-symbolizer, in the program's as addresses for
// tools/symbolize.py. Sent by a thread that waits too long for a lock this one holds.
// Runs in a signal handler, on a thread that may hold any lock: it takes none and allocates nothing.
void log_own_stack(ucontext_t* uc) {
    char out[26 * 18];
    int n = 0;
    auto add = [&](u64 a) {
        a &= 0xFFFFFFFFFFull;  // without a tag or a signature
        const u64 kernel = reinterpret_cast<u64>(&__executable_start) & 0xFFFFFFFFFFull;
        if (a >= kernel && a < (reinterpret_cast<u64>(&_etext) & 0xFFFFFFFFFFull)) a -= kernel;
        n += std::snprintf(out + n, sizeof out - n, " %llx", static_cast<unsigned long long>(a));
    };
    add(uc->uc_mcontext.pc);
    add(uc->uc_mcontext.regs[30]);
    u64 fp = uc->uc_mcontext.regs[29];
    for (int i = 0; i < 24 && fp && !(fp & 7); ++i) {
        u64 frame[2];
        iovec to{frame, sizeof frame}, from{reinterpret_cast<void*>(fp), sizeof frame};
        if (process_vm_readv(getpid(), &to, 1, &from, 1, 0) != static_cast<ssize_t>(sizeof frame)) break;
        add(frame[1]);
        if (frame[0] == fp) break;
        fp = frame[0];  // may lead down: from the signal's stack to the program's
    }
    logf("[session] thread %d is at%s", gettid(), out);
}

// ---- the end of the process ---------------------------------------------------------------

static std::atomic<int> g_stop_seen{0};
static bool stopped() {
    u64 by = process().exiting.load();
    return by && t_self && t_self->tid != by;
}
bool process_ending() { return stopped(); }

[[noreturn]] void park_thread() {
    call_ends();
    for (;;) pause();
}

void park_from_program() {
    g_stop_seen.fetch_add(1);
    park_thread();
}

// Until the others are where nothing is half done: in their programs, which they do not go back to, or in a
// wait. Those that are in the middle of a call finish it first.
static void stop_others(u64 self) {
    int asked = 0;
    auto all = live_threads();
    for (auto& th : all)
        if (th->tid != self && !th->remote && syscall(SYS_tkill, static_cast<pid_t>(th->tid / 8), SIGUSR1) == 0) ++asked;
    wake_for_end();
    {
        std::lock_guard lk(wait_mutex());
        wake_waiters();  // those that give up by themselves (Waiter::returns) look whether they have to
    }
    for (int i = 0; i < 200 && g_stop_seen.load() < asked; ++i) usleep(500);
    wait_for_calls(2000);
    for (auto& th : all) {
        if (th->tid == self || th->remote) continue;
        ke::thread_ended(th->tid);
        std::lock_guard lk(wait_mutex());
        th->exit_status = process().exit_status;
        th->exited = true;
        wake_waiters();
    }
}

// ---- threads that others suspend, look at and terminate --------------------------------------

static void merge_context(const Context& from, Context& to) {
    u32 fl = from.ContextFlags;
    if ((fl & CONTEXT_INTEGER) == CONTEXT_INTEGER) std::memcpy(to.X, from.X, 29 * sizeof(u64));
    if ((fl & CONTEXT_CONTROL) == CONTEXT_CONTROL) {
        to.X[29] = from.X[29];
        to.X[30] = from.X[30];
        to.Sp = from.Sp;
        to.Pc = from.Pc;
        to.Cpsr = from.Cpsr;
    }
    if ((fl & CONTEXT_FLOATING_POINT) == CONTEXT_FLOATING_POINT) {
        std::memcpy(to.V, from.V, sizeof to.V);
        to.Fpcr = from.Fpcr;
        to.Fpsr = from.Fpsr;
    }
}

void stop_other_threads() {
    u64 none = 0;
    if (!process().exiting.compare_exchange_strong(none, t_self->tid) && none != t_self->tid) park_thread();
    stop_others(t_self->tid);
}

static bool g_frozen = false;  // the process is in a frozen job; under wait_mutex()
static bool has_to_stop(const Thread& th) { return th.suspend_count > 0 || g_frozen; }

// wait_mutex() held.
static void update_control(Thread& th) { th.control.store(has_to_stop(th) || th.ending || th.set_context ? 1 : 0); }

// This thread is about to run its program again at uc: what others asked for happens first. `ends` false: it still has a
// call to finish, and ends after that.
static void obey(Thread* th, ucontext_t* uc, bool ends = true) {
    {
        std::unique_lock lk(wait_mutex());
        th->halted = uc;
        wait_cv().notify_all();
        while (has_to_stop(*th) && !th->ending) wait_cv().wait(lk);
        th->halted = nullptr;
        if (th->set_context) {
            u64 x18 = uc->uc_mcontext.regs[18];
            context_to_uc(*th->set_context, uc);
            uc->uc_mcontext.regs[18] = x18;
            th->set_context.reset();
        }
        update_control(*th);
    }
    if (ends && th->ending) exit_current_thread(th->ending_status);
}

// A thread that is suspended in a call goes on with the call, which may be holding what others need. But it stays at the
// place in the program from which it came until it is resumed, whatever the call does then: if it went on into a callback,
// an APC or another context, or only had its result in x0 already, registers that others read before would be those of
// another place when they are given back. From here on nobody looks at uc, unless the thread is halted or in its program.
// If only x0 is set, and the thread stands at the end of the call, the call's result still wins: pc and sp decide.
bool leave_frame(ucontext_t* uc) {
    Thread* th = t_self;
    if (!th) return false;
    th->in_call.store(nullptr);
    if (!th->control.load()) return false;
    const auto& m = uc->uc_mcontext;
    const u64 pc = m.pc, sp = m.sp;
    const u32 doing = call_leaves();
    obey(th, uc, false);
    call_returns(doing);
    return m.pc != pc || m.sp != sp;
}

// Until the thread is where it cannot run its program any more. wait_mutex() held; false if it did not get there.
static bool stop_thread(Thread& th, std::unique_lock<std::mutex>& lk, int ms) {
    for (int i = 0; i < ms; ++i) {
        // A thread that is suspended from the start has not registered a context yet.
        if (th.exited || th.halted || th.in_call.load() || !th.started) return true;
        // Between two system calls: the signal finds it in its program, or misses and is sent again.
        syscall(SYS_tkill, static_cast<pid_t>(th.tid / 8), SIGUSR1);
        wait_cv().wait_for(lk, std::chrono::milliseconds(1));
    }
    return th.exited || th.halted || th.in_call.load();
}

NTSTATUS suspend_thread(Thread& th, u32& previous) {
    std::unique_lock lk(wait_mutex());
    if (th.exited || th.ending) return st::THREAD_IS_TERMINATING;
    previous = static_cast<u32>(th.suspend_count);
    if (th.suspend_count >= 127) return st::SUSPEND_COUNT_EXCEEDED;
    ++th.suspend_count;
    update_control(th);
    // The caller itself stops at the end of this call.
    if (&th != t_self && !stop_thread(th, lk, 1000)) PN_INFO("[thread] %llu does not stop", (unsigned long long)th.tid);
    return st::SUCCESS;
}

NTSTATUS resume_thread(Thread& th, u32& previous) {
    std::lock_guard lk(wait_mutex());
    previous = static_cast<u32>(th.suspend_count);
    if (th.suspend_count > 0 && --th.suspend_count == 0) {
        update_control(th);
        wake_waiters();
    }
    return st::SUCCESS;
}

void freeze_threads() {
    const auto all = live_threads();
    std::unique_lock lk(wait_mutex());
    bool frozen;
    {
        ke::Guard g;
        frozen = ke::frozen(process().cell);
    }
    if (frozen == g_frozen) return;
    g_frozen = frozen;
    for (auto& th : all) update_control(*th);
    if (!frozen) return wake_waiters();
    for (auto& th : all)
        if (th.get() != t_self && !stop_thread(*th, lk, 1000)) PN_INFO("[thread] %llu does not stop", (unsigned long long)th->tid);
}

static bool current_context(Thread& th, Context& out) {
    const ucontext_t* uc = th.halted ? th.halted : th.in_call.load();
    if (uc) context_from_uc(uc, out);
    else if (!th.started) out = th.first;
    else return false;
    if (th.set_context) merge_context(*th.set_context, out);
    out.X[18] = th.teb;
    return true;
}

// The registers of a thread that runs are what they were at some moment, as on Windows.
NTSTATUS thread_context(Thread& th, Context& out) {
    std::unique_lock lk(wait_mutex());
    if (th.exited) return st::THREAD_IS_TERMINATING;
    bool running = !has_to_stop(th);
    if (running) ++th.suspend_count, update_control(th);
    bool ok = false;  // stopped in a call, it may just be leaving it
    for (int i = 0; i < 1000 && !ok && stop_thread(th, lk, 1000) && !th.exited; ++i) ok = current_context(th, out);
    if (running && --th.suspend_count == 0) {
        update_control(th);
        wake_waiters();
    }
    return ok ? st::SUCCESS : st::UNSUCCESSFUL;
}

NTSTATUS set_thread_context(Thread& th, const Context& in) {
    Context now;
    if (NTSTATUS s = thread_context(th, now); !nt_success(s)) return s;
    std::lock_guard lk(wait_mutex());
    if (!th.set_context) {
        th.set_context = std::make_unique<Context>();
        std::memset(th.set_context.get(), 0, sizeof(Context));
        th.set_context->ContextFlags = CONTEXT_FULL;
        merge_context(now, *th.set_context);
    }
    merge_context(in, *th.set_context);
    update_control(th);
    return st::SUCCESS;
}

void terminate_thread(const std::shared_ptr<Thread>& th, u32 status) {
    std::unique_lock lk(wait_mutex());
    if (th->exited || th->ending) return;
    th->ending = true;
    th->ending_status = status;
    update_control(*th);
    wake_waiters();
    for (int i = 0; i < 100 && !th->exited; ++i) {
        if (!th->in_call.load()) syscall(SYS_tkill, static_cast<pid_t>(th->tid / 8), SIGUSR1);
        wait_cv().wait_for(lk, std::chrono::milliseconds(1));
    }
    if (th->exited) return;
    // It is in a system call that nothing ends. It stays there and never returns to its program.
    if (th->critical) ke::critical_thread_ended(th->tid, status);
    th->exit_status = status;
    th->exited = true;
    wake_waiters();
    lk.unlock();
    key_requests_end(*th);
    ke::thread_ended(th->tid);
}

static void on_sigsys(int, siginfo_t* si, void* ucv) {
    ENTER_HOST();
    auto* uc = static_cast<ucontext_t*>(ucv);
    // Pure host threads (!t_self) or re-entrant calls inside a host syscall handler
    // (e.g. glibc dlopen'ing libnss_*.so.2 + libc.so.6 from getaddrinfo() after
    // install_seccomp() snapshotted /proc/self/maps) cannot be Windows syscalls.
    // Forward them directly as Linux syscalls from pocketnt's allowlisted .text.
    if (!t_self || t_self->in_call.load() != nullptr) {
        auto* r = uc->uc_mcontext.regs;
        errno = 0;
        long ret = ::syscall(static_cast<long>(r[8]),
                             static_cast<long>(r[0]), static_cast<long>(r[1]),
                             static_cast<long>(r[2]), static_cast<long>(r[3]),
                             static_cast<long>(r[4]), static_cast<long>(r[5]));
        r[0] = (ret == -1) ? static_cast<u64>(-errno) : static_cast<u64>(ret);
        return;
    }
    t_self->in_call.store(uc);
    const u32 nr = (*gp<u32>(uc->uc_mcontext.pc - 4) >> 5) & 0xFFFF;
    call_begins(nr);
    if (stopped()) park_thread();
    u64 pc = uc->uc_mcontext.pc;
    u32 insn = *gp<u32>(pc - 4);
    if ((insn & 0xFFE0001F) != 0xD4000001) dump_and_die("unexpected system call", si, uc);
    Call c{uc, t_self};
    dispatch_syscall((insn >> 5) & 0xFFFF, c);
    if (stopped()) park_thread();
    call_ends();
    // Whoever suspends it takes in_call for a sign that it will look here.
    const bool elsewhere = leave_frame(uc);
    if (!c.replaced && !elsewhere) c.x(0) = c.result;
    if (t_self && t_self->control.load()) obey(t_self, uc);
}

static void on_stop(int, siginfo_t*, void* ucv) {
    ENTER_HOST();
    auto* uc = static_cast<ucontext_t*>(ucv);
    if (wow::active() && wow::stopping()) return;
    // Code of the kernel that is not in our file (dcomp/) is in a call as well.
    bool in_program = !host_pc(uc->uc_mcontext.pc) && !(t_self && t_self->in_call.load());
    if (process().exiting.load(std::memory_order_relaxed)) g_stop_seen.fetch_add(1);
    if (!in_program) return;
    if (stopped()) park_thread();
    if (t_self && t_self->control.load()) obey(t_self, uc);
}

// ---- seccomp ------------------------------------------------------------------------------

static void install_seccomp() {
    FILE* f = std::fopen("/proc/self/maps", "re");
    if (!f) fatal("cannot read /proc/self/maps");
    char line[512];
    while (std::fgets(line, sizeof(line), f)) {
        unsigned long long a, b;
        char perms[8] = {};
        if (std::sscanf(line, "%llx-%llx %7s", &a, &b, perms) == 3 && perms[2] == 'x') g_host_text.emplace_back(a, b);
    }
    std::fclose(f);

    // Split ranges so each lies within one 4 GiB window; BPF compares 32 bits at a time.
    std::vector<std::pair<u64, u64>> parts;
    for (auto [a, b] : g_host_text) {
        while (a < b) {
            u64 win_end = (a | 0xFFFFFFFFull) + 1;
            u64 e = std::min(b, win_end);
            parts.emplace_back(a, e);
            a = e;
        }
    }
    constexpr u32 kIpLo = offsetof(seccomp_data, instruction_pointer);
    constexpr u32 kIpHi = kIpLo + 4;
    std::vector<sock_filter> prog;
    prog.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)));
    prog.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_AARCH64, 1, 0));
    prog.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS));
    prog.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, kIpHi));
    for (auto [a, e] : parts) {
        u32 hi = static_cast<u32>(a >> 32);
        u32 lo = static_cast<u32>(a);
        u32 last = static_cast<u32>(e - 1);
        prog.push_back(BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, hi, 0, 5));
        prog.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, kIpLo));
        prog.push_back(BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, lo, 0, 2));
        prog.push_back(BPF_JUMP(BPF_JMP | BPF_JGT | BPF_K, last, 1, 0));
        prog.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW));
        prog.push_back(BPF_STMT(BPF_LD | BPF_W | BPF_ABS, kIpHi));
    }
    prog.push_back(BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP));

    sock_fprog fp{static_cast<unsigned short>(prog.size()), prog.data()};
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) fatal("PR_SET_NO_NEW_PRIVS failed");
    if (syscall(SYS_seccomp, SECCOMP_SET_MODE_FILTER, 0, &fp) != 0) fatal("seccomp filter rejected: %s", strerror(errno));
    PN_INFO("[trap] seccomp active: %zu host code ranges pass, every other svc traps", g_host_text.size());
}

// Without the handler the question where a thread is would end its process.
void trap_report_init() {
    struct sigaction sa{};
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER | SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sa.sa_sigaction = [](int, siginfo_t*, void* uc) {
        int e = errno;
        log_own_stack(static_cast<ucontext_t*>(uc));
        ucontext_t* call = t_self && !t_self->exited ? t_self->in_call.load() : nullptr;
        if (call) {  // who called the kernel
            logf("  thread %d is in service %llx(%llx, %llx, %llx)", gettid(), (unsigned long long)call->uc_mcontext.regs[8],
                 (unsigned long long)call->uc_mcontext.regs[0], (unsigned long long)call->uc_mcontext.regs[1],
                 (unsigned long long)call->uc_mcontext.regs[2]);
            log_callers(call);
        }
        errno = e;
    };
    sigaction(SIGUSR2, &sa, nullptr);
}

// For the session's host, which runs no program: says where it was, and dies of the signal all the same.
void trap_host_init() {
    trap_report_init();
    struct sigaction sa{};
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&sa.sa_mask);
    sa.sa_sigaction = [](int sig, siginfo_t* si, void* ucv) {
        auto* uc = static_cast<ucontext_t*>(ucv);
        logf("[crash] signal %d in the session's host: addr=%llx pc=%llx lr=%llx", sig, (unsigned long long)si->si_addr,
             (unsigned long long)uc->uc_mcontext.pc, (unsigned long long)uc->uc_mcontext.regs[30]);
        log_own_stack(uc);
        dcomp::describe_fault(uc);
    };
    for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGABRT}) sigaction(s, &sa, nullptr);
}

void trap_init() {
    struct sigaction sa{};
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    sa.sa_sigaction = on_sigsys;
    sigaction(SIGSYS, &sa, nullptr);
    trap_report_init();
    sa.sa_sigaction = on_stop;
    sa.sa_flags |= SA_RESTART;
    sigaction(SIGUSR1, &sa, nullptr);
    sa.sa_flags &= ~SA_RESTART;
    sa.sa_sigaction = on_fault;
    for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE}) sigaction(s, &sa, nullptr);
    install_seccomp();
}

void block_signals() {
    sigset_t most;
    sigfillset(&most);
    for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGTRAP, SIGFPE, SIGABRT, SIGSYS}) sigdelset(&most, s);
    pthread_sigmask(SIG_SETMASK, &most, nullptr);
}

void trap_thread_init(Thread* th) {
    void* p = mmap(nullptr, kAltStack, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) fatal("no memory for a signal stack");
    set_signal_stack(p);
    th->altstack = p;
    sigset_t all;
    sigemptyset(&all);
    pthread_sigmask(SIG_SETMASK, &all, nullptr);
}

// ---- threads -----------------------------------------------------------------------------

static std::mutex g_threads_mu;
static std::unordered_map<u64, std::weak_ptr<Thread>> g_threads;

void register_thread(const std::shared_ptr<Thread>& th) {
    std::lock_guard lk(g_threads_mu);
    g_threads[th->tid] = th;
}

void unregister_thread(Thread* th) {
    std::lock_guard lk(g_threads_mu);
    g_threads.erase(th->tid);
}

std::shared_ptr<Thread> find_thread(u64 tid) {
    std::lock_guard lk(g_threads_mu);
    auto it = g_threads.find(tid);
    return it == g_threads.end() ? nullptr : it->second.lock();
}

std::vector<std::shared_ptr<Thread>> live_threads() {
    std::vector<std::shared_ptr<Thread>> out;
    {
        std::lock_guard lk(g_threads_mu);
        for (auto& [tid, w] : g_threads)
            if (auto t = w.lock()) out.push_back(std::move(t));
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) { return a->tid < b->tid; });
    return out;
}

size_t live_thread_count() {
    std::lock_guard lk(g_threads_mu);
    return g_threads.size();
}

u64 next_client_id() {
    static std::atomic<u64> next{0x100};
    return next.fetch_add(4);
}

[[noreturn]] void run_initial_thread(Thread* th, const Context& ctx) {
    t_self = th;
    trap_thread_init(th);
    // The thread starts in LdrInitializeThunk with a CONTEXT on its stack that NtContinue
    // later resumes at RtlUserThreadStart.
    u64 sp = align_down(ctx.Sp - sizeof(Context), 16);
    std::memcpy(gp<void>(sp), &ctx, sizeof(Context));
    if (sigsetjmp(th->exit_jmp, 1) == 0) {
        u64 regs[33] = {};
        regs[0] = sp;
        regs[1] = g_ntdll.base;  // LdrInitializeThunk(Context, NtdllBase)
        regs[18] = th->teb;
        regs[31] = sp;
        regs[32] = g_ntdll.LdrInitializeThunk;
        pn_enter(regs);
    }
    // NtTerminateThread jumped back here.
    if (th->win32) win32k::thread_gone(static_cast<u32>(th->tid));
    unregister_thread(th);
    key_requests_end(*th);
    ke::thread_ended(th->tid);
    {
        std::lock_guard lk(wait_mutex());
        th->exited = true;
        wake_waiters();
    }
    // Linux shows a process whose main thread has ended as dead, though the rest of it lives on:
    // that thread stays, asleep.
    call_ends();
    bool main_thread = gettid() == getpid();
    if (main_thread) block_signals();
    stack_t ss{};
    ss.ss_flags = SS_DISABLE;
    sigaltstack(&ss, nullptr);
    munmap(th->altstack, kAltStack);
    for (void* s : th->callout_stacks) munmap(s, kAltStack);
    u64 b = th->stack_alloc, z = 0;
    if (b) AddressSpace::get().free(b, z, MEM_RELEASE);
    if (u64 b32 = th->wow_stack, n = 0; b32) AddressSpace::get().free(b32, n, MEM_RELEASE);
    while (main_thread) pause();
    pthread_exit(nullptr);
}

void exit_current_thread(u32 status) {
    Thread* th = t_self;
    if (!th) exit_process(status);
    if (th->critical) ke::critical_thread_ended(th->tid, status);
    th->exit_status = status;
    siglongjmp(th->exit_jmp, 1);
}

void exit_process(u32 status) {
    // Also on a thread that is not Windows', when another process ends this one (ke::end_process): that comes
    // before what a program still does at its own end. Two threads may want to, the first does.
    static std::atomic<bool> leaving{false};
    if (leaving.exchange(true)) park_thread();
    const u64 self = t_self ? t_self->tid : static_cast<u64>(gettid()) * 8 + 1;
    process().exiting = self;
    stop_others(self);
    {
        std::lock_guard lk(wait_mutex());
        process().exit_status = status;
        process().exited = true;
        wake_waiters();
    }
    PN_INFO("[process] exit status 0x%x", status);
    if (wow::active()) wow::flush_aot();
    if (wow::active() && g_verbose >= 1) wow::log_engine();
    dcomp::process_exit();
    win32k::process_gone(static_cast<u32>(getpid()) * 8);
    release_files();
    ke::detach(status);
    console_shutdown();
    child_report_exit(status);
    win32k::last_thread();
    call_ends();
    _exit(static_cast<int>(status & 0xFF ? status & 0xFF : (status ? 1 : 0)));
}

namespace {
struct StartInfo {
    std::shared_ptr<Thread> th;
    Context ctx;
    sem_t started;
};
}  // namespace

static void* host_thread_main(void* p) {
    auto* si = static_cast<StartInfo*>(p);
    std::shared_ptr<Thread> th = si->th;
    Context ctx = si->ctx;
    // Thread ids come from the host thread id, so they are unique across processes.
    th->tid = static_cast<u64>(gettid()) * 8 + 4;
    *gp<u64>(th->teb + 0x48) = th->tid;   // ClientId.UniqueThread
    *gp<u64>(th->teb + 0x7E0) = th->tid;  // RealClientId.UniqueThread
    if (wow::active()) wow::thread_id(*th);
    register_thread(th);
    sem_post(&si->started);
    run_when_resumed(th.get(), ctx);
}

void run_when_resumed(Thread* th, Context ctx) {
    {
        std::unique_lock lk(wait_mutex());
        wait_cv().wait(lk, [&] { return th->suspend_count == 0 || th->exited || th->ending; });
        if (th->set_context) merge_context(*th->set_context, ctx), th->set_context.reset();
        th->started = true;
        update_control(*th);
    }
    run_initial_thread(th, ctx);
}

NTSTATUS create_thread(u64 start, u64 param, bool suspended, u64 reserve, u64 commit, std::shared_ptr<Thread>& out) {
    auto th = std::make_shared<Thread>();
    th->start = start;
    th->param = param;
    th->suspend_count = suspended ? 1 : 0;
    NTSTATUS s = setup_thread_memory(th.get(), reserve, commit);
    if (!nt_success(s)) return s;
    StartInfo si;
    si.th = th;
    update_control(*th);
    std::memset(&si.ctx, 0, sizeof(Context));
    si.ctx.ContextFlags = CONTEXT_FULL;
    si.ctx.Pc = g_ntdll.RtlUserThreadStart;
    si.ctx.X[0] = start;
    si.ctx.X[1] = param;
    si.ctx.X[18] = th->teb;
    si.ctx.Sp = th->stack_base;
    si.ctx.Fpcr = 0;
    if (wow::active()) wow::start_context(*th, start, param);
    th->first = si.ctx;
    th->started = false;
    sem_init(&si.started, 0, 0);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    pthread_t t;
    int rc = pthread_create(&t, &attr, host_thread_main, &si);
    pthread_attr_destroy(&attr);
    if (rc != 0) return st::INSUFFICIENT_RESOURCES;
    sem_wait(&si.started);
    sem_destroy(&si.started);
    out = th;
    return st::SUCCESS;
}

}  // namespace pn
