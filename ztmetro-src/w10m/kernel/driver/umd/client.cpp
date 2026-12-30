#include "client.hpp"

#include <stdio.h>

extern "C" __declspec(dllimport) long NtDisplayString(void*);
void say(const char* f, ...) {
    char s[300];
    va_list a;
    va_start(a, f);
    vsnprintf(s, sizeof s, f, a);
    va_end(a);
    WCHAR w[300];
    int n = 0;
    for (; s[n]; ++n) w[n] = WCHAR(s[n]);
    struct { USHORT size, room; WCHAR* text; } u = {USHORT(n * 2), USHORT(n * 2), w};
    NtDisplayString(&u);
}

namespace {
struct KmtEscape {  // D3DKMT_ESCAPE
    UINT adapter, device, type, flags;
    void* data;
    UINT size, context;
};
LONG(WINAPI* g_escape)(const KmtEscape*);
#if defined(_M_ARM) || defined(__arm__)
constexpr u32 kArena = 32u << 20, kLargest = 4u << 20;
constexpr u64 kReclaimBudget = 96u << 20;
#else
constexpr u32 kArena = 64u << 20, kLargest = 4u << 20;
constexpr u64 kReclaimBudget = 256u << 20;
#endif
}  // namespace

bool Client::escape(u32 op, u32 a, u32& b, u64& p) {
    gpu::Escape e{gpu::Escape::kMagic, op, a, b, p, link_, 0};
    KmtEscape k{gpu::kGpuAdapter, 0, 0, 0, &e, sizeof e, 0};
    LONG s = g_escape(&k);
    b = e.b;
    p = e.p;
    link_ = e.link;
    return s >= 0;
}

bool Client::connect() {
    g_escape = reinterpret_cast<decltype(g_escape)>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTEscape")));
    u32 b = 0;
    u64 p = 0;
    if (!g_escape || !escape(gpu::Escape::Connect, 0, b, p)) return false;
    header_ = reinterpret_cast<gpu::Header*>(static_cast<uintptr_t>(p));
    ring_ = reinterpret_cast<u8*>(static_cast<uintptr_t>(p)) + gpu::kHeader;
    head_ = header_->head;
    return true;
}

bool Client::refuses(u32 needs, bool shader) {
    u32 b = 0, lacks = header_->lacks & needs;
    if (shader && ++shaders_ == header_->fail_shader) lacks |= gpu::FailsForTest;
    if (!lacks || lost()) return false;
    u64 p = 0;
    escape(gpu::Escape::Unfit, lacks, b, p);
    return true;
}

Client* Client::present_ = nullptr;
SRWLOCK Client::once_ = SRWLOCK_INIT;

Client* Client::open() {
    AcquireSRWLockExclusive(&once_);
    if (!present_ || present_->lost()) {  // a lost one belongs to its devices until the last of them is gone
        auto* c = new Client;
        present_ = c->connect() ? c : nullptr;
        if (!present_) delete c;
    }
    Client* c = present_;
    if (c) ++c->users_;
    ReleaseSRWLockExclusive(&once_);
    return c;
}

void Client::close(Client* c) {
    AcquireSRWLockExclusive(&once_);
    const bool last = !--c->users_;
    if (last && present_ == c) present_ = nullptr;
    ReleaseSRWLockExclusive(&once_);
    if (!last) return;
    u32 b = 0;
    u64 p = 0;
    c->escape(gpu::Escape::Disconnect, 0, b, p);
    for (void* m : c->own_) VirtualFree(m, 0, MEM_RELEASE);
    delete c;
}

void Client::wake() {
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!header_->sleeping) return;
    u32 b = 0;
    u64 p = 0;
    header_->sleeping = 0;
    escape(gpu::Escape::Wake, 0, b, p);
}

void* Client::reserve(u32 size) {
    u32 at = head_ & (gpu::kRingSize - 1), left = gpu::kRingSize - at;
    u32 need = size > left ? left + size : size;
    for (int spins = 0; gpu::kRingSize - (head_ - __atomic_load_n(&header_->tail, __ATOMIC_ACQUIRE)) < need; ++spins) {
        wake();
        if (header_->lost) header_->tail = head_;  // nobody reads: what is written does not matter
        else if (spins > 100) Sleep(1);
        else YieldProcessor();
    }
    if (size > left) {
        auto* pad = reinterpret_cast<gpu::Command*>(ring_ + at);
        pad->op = gpu::Op::Pad;
        pad->size = left;
        head_ += left;
        at = 0;
    }
    pending_ = size;
    return ring_ + at;
}

void Client::push() {
    head_ += pending_;
    __atomic_store_n(&header_->head, head_, __ATOMIC_RELEASE);
}

u32 Client::flush() {
    auto* c = command<gpu::FlushCmd>(gpu::Op::Flush);
    c->serial = serial_;
    push();
    wake();
    return serial_++;
}

bool Client::wait(u32 serial) {
    if (int(serial - serial_) >= 0) flush();
    for (int i = 0; i < 500; ++i) {
        if (done(serial)) return true;
        YieldProcessor();
    }
    for (int seconds = 0; !done(serial); ++seconds) {
        if (header_->lost) return false;
        if (seconds == 10) {
            say("[pntd3d] the GPU has not answered for 10 s");
            header_->lost = 1;
            return false;
        }
        u32 b = 1000;
        u64 p = 0;
        escape(gpu::Escape::Wait, serial, b, p);
    }
    return true;
}

bool Client::poll(u32 serial) {
    if (done(serial)) return true;
    if (const u64 now = GetTickCount64(); !header_->lost && now - looked_ >= 100) {
        looked_ = now;
        u32 b = 0;
        u64 p = 0;
        escape(gpu::Escape::Wait, serial, b, p);
    }
    return done(serial);
}

void Client::fast_copy(void* dst, const void* src, u32 bytes) {
    if (!bytes) return;
#if defined(__arm__) || defined(_M_ARM)
    if (bytes >= 32768u && g_escape) {
        gpu::CopyArgs args{static_cast<u64>(reinterpret_cast<uintptr_t>(dst)),
                           static_cast<u64>(reinterpret_cast<uintptr_t>(src))};
        u32 b = 0;
        u64 p = static_cast<u64>(reinterpret_cast<uintptr_t>(&args));
        if (escape(gpu::Escape::Copy, bytes, b, p)) return;
    }
#endif
    memcpy(dst, src, bytes);
}

u32 Client::add_arena(gpu::ArenaKind kind, u64 size) {
    u32 b = 0;
    u64 p = size;
    if (header_->lost || !escape(gpu::Escape::AddArena, kind, b, p)) {
        // After a loss the program still writes to its buffers until it notices.
        if (void* m = header_->lost ? VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) : nullptr) {
            own_.push_back(m);
            bases_.push_back(static_cast<u8*>(m));
            return u32(bases_.size() - 1);
        }
        say("[pntd3d] no memory for %u MB", u32(size >> 20));
        return 0;
    }
    if (bases_.size() <= b) bases_.resize(b + 1);
    bases_[b] = reinterpret_cast<u8*>(static_cast<uintptr_t>(p));
    return b;
}

void Client::reclaim() {
    while (used_at_ < used_.size() && done(used_[used_at_].serial)) {
        const Slice& s = used_[used_at_++].slice;
        used_bytes_ -= s.size;
        Pool& p = pools_[s.kind];
        if (s.size <= kLargest) {
            p.free[__builtin_ctz(s.size) - 8].push_back(s);
            continue;
        }
        size_t i = 0;
        while (i < p.big.size() && (p.big[i].arena < s.arena || (p.big[i].arena == s.arena && p.big[i].offset < s.offset))) ++i;
        p.big.insert(p.big.begin() + long(i), {s.arena, s.offset, s.size});
        auto join = [&](size_t a) {
            auto &x = p.big[a], &y = p.big[a + 1];
            if (x.arena != y.arena || x.offset + x.size != y.offset) return;
            x.size += y.size;
            p.big.erase(p.big.begin() + long(a) + 1);
        };
        if (i + 1 < p.big.size()) join(i);
        if (i > 0) join(i - 1);
    }
    if (used_at_ == used_.size()) used_.clear(), used_at_ = 0;
    else if (used_at_ > 4096) used_.erase(used_.begin(), used_.begin() + long(used_at_)), used_at_ = 0;
}

Slice Client::take(u32 size, gpu::ArenaKind kind) {
    Pool& p = pools_[kind];
    if (size < 256) size = 256;
    if (size <= kLargest) {
        u32 c = 32 - u32(__builtin_clz(size - 1));  // rounded up to a power of two
        size = 1u << c;
        auto& f = p.free[c - 8];
        if (f.empty()) reclaim();
        if (f.empty() && used_bytes_ > kReclaimBudget) wait(used_[used_at_].serial), reclaim();
        if (!f.empty()) {
            Slice s = f.back();
            f.pop_back();
            return s;
        }
        if (p.bump.size < size) {  // what is left of the old one goes to the lists
            while (p.bump.size >= 256) {
                u32 part = 1u << (31 - __builtin_clz(p.bump.size));
                if (part > kLargest) part = kLargest;
                p.free[__builtin_ctz(part) - 8].push_back({p.bump.arena, p.bump.offset, part, u8(kind)});
                p.bump.offset += part, p.bump.size -= part;
            }
            u32 a = add_arena(kind, kArena);
            if (!a) return {};
            p.bump = {a, 0, kArena - gpu::kArenaTail};
        }
        Slice s{p.bump.arena, p.bump.offset, size, u8(kind)};
        p.bump.offset += size, p.bump.size -= size;
        return s;
    }
    size = (size + 0xFFFF) & ~0xFFFFu;
    for (int pass = 0; pass < 3; ++pass) {
        for (size_t i = 0; i < p.big.size(); ++i) {
            Range& r = p.big[i];
            if (r.size < size) continue;
            Slice s{r.arena, r.offset, size, u8(kind)};
            r.offset += size, r.size -= size;
            if (!r.size) p.big.erase(p.big.begin() + long(i));
            return s;
        }
        if (pass == 0) {
            reclaim();
            if (used_bytes_ > kReclaimBudget) wait(used_[used_at_].serial), reclaim();
        } else if (pass == 1) {
            u32 room = size > kArena - gpu::kArenaTail ? size : kArena - gpu::kArenaTail;
            u32 a = add_arena(kind, u64(room) + gpu::kArenaTail);
            if (!a) return {};
            p.big.push_back({a, 0, room});
        }
    }
    return {};
}

void Client::give(const Slice& s) {
    if (!s) return;
    used_.push_back({s, serial_});
    used_bytes_ += s.size;
}

u32 Client::new_id(int table) {
    auto& t = ids_[table];
    if (t.free.empty()) return t.next++;
    u32 id = t.free.back();
    t.free.pop_back();
    return id;
}
