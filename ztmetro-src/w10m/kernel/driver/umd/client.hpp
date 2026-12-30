// The driver's side of the ring and of the shared memory (common/protocol.hpp).
#pragma once
#include <windows.h>

#include <vector>

#include "../common/protocol.hpp"

using gpu::u32;
using gpu::u64;
using gpu::u8;

void say(const char* f, ...);
struct SharedImage;

// Memory both the program and the GPU see.
struct Slice {
    u32 arena = 0, offset = 0, size = 0;
    u8 kind = 0;
    explicit operator bool() const { return arena; }
    gpu::Place place(u32 more = 0) const { return {arena, offset + more}; }
};

class Client {
public:
    // Each adapter and device has the client it was made with, until its end: open() for each, and close() for each. When
    // the Vulkan process of the present one is lost, the next open() connects to a new one. Null: there is none.
    static Client* open();
    static void close(Client* c);

    // Everything below is under this lock.
    SRWLOCK lock = SRWLOCK_INIT;
    const gpu::Header& header() const { return *header_; }

    // Room for a command of `size` bytes, to be filled in before push().
    void* reserve(u32 size);
    void push();
    template <typename T>
    T* command(gpu::Op op, u32 extra = 0) {
        u32 size = (sizeof(T) + extra + 7) & ~7u;
        T* c = static_cast<T*>(reserve(size));
        c->op = op;
        c->size = size;
        return c;
    }

    u32 serial() const { return serial_; }  // of the submission that is being put together
    u32 flush();                            // returns the number of the submission it has ended
    bool done(u32 serial) const { return int(header_->completed - serial) >= 0; }
    bool wait(u32 serial);                  // flushes if it has to; false: the Vulkan process is lost
    bool poll(u32 serial);                  // done(), for programs that ask again and again: also notices a loss
    // Whether the GPU lacks something for a shader that needs these (Lack), or for a query. Then the kernel gives the GPU up
    // for the session, and this client is lost.
    bool refuses(u32 needs, bool shader = true);
    bool lost() const { return header_->lost; }  // what is written then goes nowhere, and every wait fails

    Slice take(u32 size, gpu::ArenaKind kind);
    void give(const Slice& s);  // once the current submission is done
    u8* at(const Slice& s) const { return bases_[s.arena] + s.offset; }
    void fast_copy(void* dst, const void* src, u32 bytes);

    u32 new_id(int table);
    void free_id(int table, u32 id) { ids_[table].free.push_back(id); }
    u32 context = 0;  // whose commands these are
    std::vector<SharedImage*> shared;  // the textures that other processes see too, each once (main.cpp)

private:
    bool connect();
    bool escape(u32 op, u32 a, u32& b, u64& p);
    void wake();
    u32 add_arena(gpu::ArenaKind kind, u64 size);
    void reclaim();
    static Client* present_;
    static SRWLOCK once_;
    u32 users_ = 0, link_ = 0, shaders_ = 0;
    u64 looked_ = 0;
    std::vector<void*> own_;  // arenas after the loss: only memory

    gpu::Header* header_ = nullptr;
    u8* ring_ = nullptr;
    u32 head_ = 0, pending_ = 0, serial_ = 1;
    std::vector<u8*> bases_{nullptr};

    struct Range { u32 arena, offset, size; };
    struct Pool {
        std::vector<Slice> free[16];  // of 256 bytes, 512, ... up to 4 MB
        Range bump{};
        std::vector<Range> big;       // free parts of the arenas for larger ones
    } pools_[2];
    struct Used { Slice slice; u32 serial; };
    std::vector<Used> used_;          // in the order of their submissions
    size_t used_at_ = 0;
    u64 used_bytes_ = 0;
    struct Ids { u32 next = 1; std::vector<u32> free; } ids_[16];
};

struct Locked {
    Client& c;
    explicit Locked(Client& c) : c(c) { AcquireSRWLockExclusive(&c.lock); }
    ~Locked() { ReleaseSRWLockExclusive(&c.lock); }
};
