// The translator of ARM32 code on an ARM64 Mac, without the kernel: runs the pieces of a sweep.bin (tests/sweep.py) with the
// configuration of src/wow/engine.cpp and writes what came out, as tests/arm32/sweep.c does on the device. The program's
// memory is 4 GB somewhere, with nothing in it but the regions of the test. What wow64 and the kernel add, only the device shows.
#include <signal.h>
#include <sys/mman.h>
#include <sys/ucontext.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <vector>

#include <dynarmic/interface/A32/a32.h>
#include <dynarmic/interface/A32/config.h>
#include <dynarmic/interface/A32/coprocessor.h>
#include <dynarmic/interface/A32/pocketnt.h>

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
namespace jit = Dynarmic::A32;

enum : u32 {
    kData = 0x30000000, kDataSize = 0x4000,
    kStack = 0x30100000, kStackSize = 0x20000, kStackTop = kStack + 0x18800, kStackLow = kStackTop - 0x1000,
    kCode = 0x31000000, kSlots = 2048, kSlot = 32,
    kAlone = 0x31100000, kAloneSize = 0x20000,
};
struct State { u32 r[13], sp, lr, cpsr, fpscr, zero; u64 d[32]; };
struct Case { u32 state, want, pc; u16 halfwords, alone, code[12]; };
struct Head { u32 magic, states, cases, zero; };
struct Result { u32 status, address, pc, data, stack, zero; State s; };

static u32 fresh(u32 i) { return (i * 0x01000193u) ^ 0x5A5A1234u; }
static u16 illegal(u32 i) { return static_cast<u16>(0xDE10 + (i * 37) % 0x60); }
static u32 rotated(u32 h, u32 w) { h = (h ^ w) * 0x9E3779B1u; return h << 13 | h >> 19; }

static u8* g_base;
template <class T> static T* at(u32 a) { return reinterpret_cast<T*>(g_base + a); }
static std::unique_ptr<jit::Jit> g_jit;
static bool g_faulted, g_raised;
static u32 g_address, g_pc;
static u8 g_it;

[[noreturn]] static void die(const char* why, u64 what = 0) {
    std::fprintf(stderr, "%s %llx\n", why, static_cast<unsigned long long>(what));
    std::exit(2);
}

struct Memory final : jit::UserCallbacks {
    std::optional<u32> MemoryReadCode(u32 a) override {
        if ((a >= kCode && a < kCode + kSlots * kSlot) || (a >= kAlone && a < kAlone + kAloneSize)) return *at<u32>(a);
        return std::nullopt;
    }
    u8 MemoryRead8(u32 a) override { die("a read by a callback", a); }
    u16 MemoryRead16(u32 a) override { die("a read by a callback", a); }
    u32 MemoryRead32(u32 a) override { die("a read by a callback", a); }
    u64 MemoryRead64(u32 a) override { die("a read by a callback", a); }
    void MemoryWrite8(u32 a, u8) override { die("a write by a callback", a); }
    void MemoryWrite16(u32 a, u16) override { die("a write by a callback", a); }
    void MemoryWrite32(u32 a, u32) override { die("a write by a callback", a); }
    void MemoryWrite64(u32 a, u64) override { die("a write by a callback", a); }
    void InterpreterFallback(u32 pc, size_t) override { die("no translation for", pc); }
    void CallSVC(u32) override {}
    void ExceptionRaised(u32 pc, jit::Exception e) override {
        g_raised = true, g_pc = pc, g_it = static_cast<u8>(static_cast<u32>(e) >> 8);
        if ((static_cast<u32>(e) & 0xFF) == static_cast<u32>(jit::Exception::NoExecuteFault)) g_faulted = true, g_address = pc;
        g_jit->HaltExecution(Dynarmic::HaltReason::UserDefined1);
    }
    void AddTicks(u64) override {}
    u64 GetTicksRemaining() override { return ~0ull >> 1; }
};

struct System final : jit::Coprocessor {
    using CR = jit::CoprocReg;
    std::optional<Callback> CompileInternalOperation(bool, unsigned, CR, CR, CR, unsigned) override { return std::nullopt; }
    CallbackOrAccessOneWord CompileSendOneWord(bool, unsigned, CR, CR, unsigned) override { return {}; }
    CallbackOrAccessTwoWords CompileSendTwoWords(bool, unsigned, CR) override { return {}; }
    CallbackOrAccessOneWord CompileGetOneWord(bool, unsigned, CR, CR, unsigned) override { return {}; }
    CallbackOrAccessTwoWords CompileGetTwoWords(bool, unsigned, CR) override { return {}; }
    std::optional<Callback> CompileLoadWords(bool, bool, CR, std::optional<u8>) override { return std::nullopt; }
    std::optional<Callback> CompileStoreWords(bool, bool, CR, std::optional<u8>) override { return std::nullopt; }
};

static const Case* g_now;

static void on_fault(int sig, siginfo_t*, void* context) {
    auto& m = *static_cast<ucontext_t*>(context)->uc_mcontext;
    const u64 pc = m.__ss.__pc, far = m.__es.__far, base = reinterpret_cast<u64>(g_base);
    const u64 next = jit::IsTranslatedCode(pc) ? jit::AfterFault(pc) : 0;
    if (!next || (sig != SIGILL && (far < base || far >= base + (1ull << 32) + 64))) {
        std::fprintf(stderr, "signal %d at %llx, address %llx; piece at %x:", sig, pc, far - base, g_now ? g_now->pc : 0);
        for (u32 i = 0; g_now && i < g_now->halfwords; ++i) std::fprintf(stderr, " %04x", g_now->code[i]);
        std::fprintf(stderr, "\n");
        std::_Exit(3);
    }
    g_faulted = true, g_address = static_cast<u32>(far - base);
    m.__ss.__pc = next;
}

static u32 data_sum() {
    u32 h = 0;
    for (u32 i = 0; i < kDataSize / 4; ++i) h = rotated(h, at<u32>(kData)[i]);
    return h;
}

static void place(const Case& c) {
    u16* to = at<u16>(c.pc);
    u32 i = 0;
    for (; i < c.halfwords; ++i) to[i] = c.code[i];
    if (!c.alone) for (; (c.pc + 2 * i) & (kSlot - 1); ++i) to[i] = illegal((c.pc >> 1) + i);
}

static std::vector<u8> all_of(const char* name) {
    FILE* f = std::fopen(name, "rb");
    if (!f) die("cannot open the file");
    std::vector<u8> v;
    u8 part[65536];
    for (size_t n; (n = std::fread(part, 1, sizeof part, f));) v.insert(v.end(), part, part + n);
    std::fclose(f);
    return v;
}

int main(int argc, char** argv) {
    if (argc < 3) die("sweep_mac FILE OUT [bare]     bare: as on a processor without CRC32, AES and SHA");
    const std::vector<u8> file = all_of(argv[1]);
    const auto* head = reinterpret_cast<const Head*>(file.data());
    const auto* states = reinterpret_cast<const State*>(head + 1);
    const auto* cases = reinterpret_cast<const Case*>(states + head->states);
    if (head->magic != 0x33505753) die("not a sweep.bin");
    std::vector<Result> results(head->cases);

    g_base = static_cast<u8*>(mmap(nullptr, (1ull << 32) + 65536, PROT_NONE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE, -1, 0));
    if (g_base == MAP_FAILED) die("no room");
    for (auto [a, size] : {std::pair<u32, u32>{kData, kDataSize}, {kStack, kStackSize}, {kCode, kSlots * kSlot}, {kAlone, kAloneSize}})
        if (mprotect(g_base + a, size, PROT_READ | PROT_WRITE)) die("no memory at", a);

    stack_t other{};
    other.ss_size = 1 << 16, other.ss_sp = std::malloc(other.ss_size);
    sigaltstack(&other, nullptr);
    struct sigaction act{};
    act.sa_sigaction = on_fault, act.sa_flags = SA_SIGINFO | SA_ONSTACK;
    for (int s : {SIGSEGV, SIGBUS, SIGILL}) sigaction(s, &act, nullptr);

    Memory memory;
    jit::UserConfig c{};  // as in src/wow/engine.cpp
    c.callbacks = &memory;
    c.coprocessors[15] = std::make_shared<System>();
    c.arch_version = jit::ArchVersion::v8;
    c.define_unpredictable_behaviour = true;
    c.always_little_endian = true;
    c.enable_cycle_counting = false;
    c.code_cache_size = 64 << 20;
    c.fastmem_pointer = reinterpret_cast<u64>(g_base);
    c.recompile_on_fastmem_failure = false;
    c.leave_on_fastmem_failure = true;
    c.check_halt_on_memory_access = true;
    if (argc > 3) c.host = {false, false, false, false, false};
    g_jit = std::make_unique<jit::Jit>(c);
    jit::Jit& j = *g_jit;

    for (u32 i = 0; i < kDataSize / 4; ++i) at<u32>(kData)[i] = fresh((kData >> 2) + i);
    for (u32 i = 0; i < kAloneSize / 2; ++i) at<u16>(kAlone)[i] = illegal((kAlone >> 1) + i);
    const u32 fresh_data = data_sum();
    const std::vector<u8> fresh_bytes(at<u8>(kData), at<u8>(kData) + kDataSize);
    u32 wrong = 0;
    for (u32 n = 0; n < head->cases; ++n) {
        const Case& p = cases[n];
        g_now = &p;
        if (p.alone) {
            if (n && cases[n - 1].alone) {
                for (u32 i = 0; i < 12; ++i) at<u16>(cases[n - 1].pc)[i] = illegal((cases[n - 1].pc >> 1) + i);
                j.InvalidateCacheRange(cases[n - 1].pc - 64, 256);
            }
            place(p);
            j.InvalidateCacheRange(p.pc - 64, 256);
        } else if (n % kSlots == 0) {
            for (u32 i = 0; i < kSlots * kSlot / 2; ++i) at<u16>(kCode)[i] = illegal((kCode >> 1) + i);
            for (u32 i = n; i < head->cases && i < n + kSlots && !cases[i].alone; ++i) place(cases[i]);
            j.ClearCache();
        }
        for (u32 a = kStackLow; a < kStackTop; a += 4) *at<u32>(a) = fresh(a >> 2);
        const State& s = states[p.state];
        std::memcpy(j.Regs().data(), s.r, 60);
        j.Regs()[15] = p.pc;
        j.SetCpsr(s.cpsr | 0x30);
        j.SetFpscr(s.fpscr);
        std::memcpy(j.ExtRegs().data(), s.d, 256);
        j.ClearExclusiveState();
        g_faulted = g_raised = false, g_address = g_it = 0;
        while (!g_faulted && !g_raised) j.Run();
        j.ClearHalt(Dynarmic::HaltReason::UserDefined1);

        Result& o = results[n];
        o.status = g_faulted ? 0xC0000005 : 0xC000001D;
        o.address = g_address;
        o.pc = g_raised ? g_pc : j.Regs()[15];
        std::memcpy(o.s.r, j.Regs().data(), 60);
        u32 cpsr = j.Cpsr();
        if (g_raised) cpsr = (cpsr & ~0x0600FC00u) | (g_it & 3u) << 25 | (g_it & 0xFCu) << 8;
        o.s.cpsr = cpsr & 0xFE0FFC00, o.s.fpscr = j.Fpscr(), o.s.zero = 0;
        std::memcpy(o.s.d, j.ExtRegs().data(), 256);
        const bool same = !std::memcmp(at<u8>(kData), fresh_bytes.data(), kDataSize);
        o.data = same ? fresh_data : data_sum();
        if (!same) std::memcpy(at<u8>(kData), fresh_bytes.data(), kDataSize);
        for (u32 a = o.s.sp & ~3u; a >= kStackLow && a < kStackTop; a += 4) o.stack = rotated(o.stack, *at<u32>(a));
        u32 h = 0;
        for (u32 i = 0; i < sizeof o / 4; ++i) h = rotated(h, reinterpret_cast<u32*>(&o)[i]);
        wrong += h != p.want;
    }
    FILE* out = std::fopen(argv[2], "wb");
    if (!out || std::fwrite(results.data(), sizeof(Result), results.size(), out) != results.size()) die("cannot write the results");
    std::fclose(out);
    std::printf("%u pieces of code, %u with another result\n", head->cases, wrong);
    return wrong != 0;
}
