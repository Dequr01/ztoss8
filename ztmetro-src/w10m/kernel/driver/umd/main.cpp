// pntd3d.dll: the user-mode display driver for the phone's GPU. It keeps no pictures itself: it
// turns the runtime's calls into commands for the process that has the Vulkan driver, and hands
// out the memory textures and buffers go through.
#include <math.h>
#include <string.h>

#include <algorithm>

#include "client.hpp"
#include "ddi.hpp"

using namespace gpu;

namespace {

enum Table { Images, Buffers, Views, Shaders, Layouts, Blends, Depths, Rasters, Samplers, Queries, Contexts };

constexpr HRESULT kStillDrawing = HRESULT(0x887B0001);  // DXGI_DDI_ERR_WASSTILLDRAWING, not DXGI's own

struct FormatInfo {
    u8 bytes, block;
};
// Video: a byte of luma for each texel, then rows of the same length with the two of colour for each four. On the GPU these are two
// images of plain formats, so it need not know such a thing itself; in memory they lie one after the other. A view says by its format
// which of the two it means.
enum { kNV12 = 103, kLuma = 61, kColour = 49 };  // the latter two: R8_UNORM and R8G8_UNORM
FormatInfo format_info(u32 f) {
    static constexpr u8 k[] = {0, 16, 16, 16, 16, 12, 12, 12, 12, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4,
                               4, 4, 4, 4, 4, 4, 4, 4, 4, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 4, 4, 4};
    if (f < sizeof k) return {k[f], 1};
    if (f >= 70 && f <= 84) return {u8(f <= 72 || (f >= 79 && f <= 81) ? 8 : 16), 4};
    if (f >= 94 && f <= 99) return {16, 4};
    if (f == kNV12) return {1, 1};
    return {u8(f == 85 || f == 86 || f == 115 ? 2 : 4), 1};
}
u32 max_u(u32 a, u32 b) { return a > b ? a : b; }
u32 min_u(u32 a, u32 b) { return a < b ? a : b; }

constexpr HRESULT kRemoved = HRESULT(0x88760870);  // D3DDDIERR_DEVICEREMOVED

struct Surface {  // of a resource that is shown: a copy the kernel can read
    Slice memory;
    HANDLE resource = nullptr;  // the runtime's, when the kernel knows it as a resource
    UINT allocation = 0;
    u32 pitch = 0;
    u8* shared = nullptr;  // where the kernel keeps it for other processes too, WARP among them; then without `memory`,
    SharedImage* image = nullptr;  // but with this
    bool newer = false;  // a buffer of the window manager's own swap chain: the frame to be seen in it is in `memory`, not in its image
};
struct Resource {
    u32 id;
    u32 colour;       // of a texture in NV12: the second image
    bool buffer, staging;
    u8 usage;
    bool gpu_writes;  // the GPU may have written to it since the processor did
    bool presents;    // made to be shown
    u32 bytes;        // of a buffer, or of a staging texture in all
    u32 format, dimension, width, height, depth, mips, layers, samples, bind, stride;
    Slice written;    // how many bytes stream output has put in this buffer
    Slice memory;     // a buffer's, a staging or dynamic texture's
    u32 busy;         // the last submission that uses a staging resource
    u32 mapped;       // which part of a dynamic texture
    Surface* surface;

    struct Part { u32 offset, w, h, d, row, slice; };
    Part part(u32 mip) const {
        auto f = format_info(format);
        Part p{0, max_u(1, width >> mip), max_u(1, height >> mip), max_u(1, depth >> mip), 0, 0};
        p.row = (p.w + f.block - 1) / f.block * f.bytes;
        p.slice = (p.h + f.block - 1) / f.block * p.row;
        if (format == kNV12) p.slice += p.h / 2 * p.row;
        return p;
    }
    bool planar() const { return !buffer && format == kNV12; }
    // One of the two images, as a texture of its own; not for where it lies in memory.
    Resource plane(bool second) const {
        Resource r = *this;
        r.format = second ? kColour : kLuma;
        if (second) r.id = colour, r.width /= 2, r.height /= 2;
        return r;
    }
    // Subresource s of a texture that lies in memory: all levels of one layer, then the next.
    Part linear(u32 s) const {
        u32 mip = s % mips, layer = s / mips, at = 0, all = 0;
        for (u32 m = 0; m < mips; ++m) {
            Part p = part(m);
            if (m == mip) at = all;
            all += (p.slice * p.d + 63) & ~63u;
        }
        Part p = part(mip);
        p.offset = at + layer * all;
        return p;
    }
    u32 linear_size() const {
        u32 all = 0;
        for (u32 m = 0; m < mips; ++m) {
            Part p = part(m);
            all += (p.slice * p.d + 63) & ~63u;
        }
        return all * layers;
    }
};
struct ViewObject {
    u32 id;
    ViewKind kind;
    Resource* of;
    Slice counter;
};
struct Numbered {
    u32 id;
};
// A shared texture in the pipeline: `where` is the stage that reads it, or one of these.
enum { ReadByCompute = 5, DrawnTo, DrawUav, ComputeUav };
struct Bound {
    Resource* r;
    u32 where, slot;
};
struct Query {
    u32 id, kind;
    u32 serial;
    Slice result;
    bool began, ended;
};
struct Device {
    Client* client;
    u32 context;
    Handle runtime, core;
    void* const* kernel;     // D3DDDI_DEVICECALLBACKS
    void* const* callbacks;  // D3D11DDI_CORELAYER_DEVICECALLBACKS
    void** dxgi;             // DXGI_DDI_BASE_CALLBACKS
    HANDLE present;          // the kernel's context
    u32 cs_uav[64];
    bool skip;               // a predicate says not to draw
    Resource* streams[4];
    Resource* vertices;      // in slot 0, for DrawAuto
    std::vector<Bound>* bound;  // the shared textures in the pipeline: nearly always few or none
    UINT vertex_stride, vertex_offset;
    Slice frame;             // where a frame comes back that goes to the window manager: one is enough, a present waits for it
    u32 shown;               // the image of the last frame in a swap chain that no other process sees

    // The Vulkan process is gone: the program has to make a new device.
    HRESULT removed() { return error(kRemoved), kRemoved; }
    void error(HRESULT e) { reinterpret_cast<void (*)(Handle, HRESULT)>(callbacks[0])(core, e); }
};

Device& dev(Handle h) { return *static_cast<Device*>(h.p); }

// The lock, with this device's commands.
struct Use : Locked {
    Device& d;
    explicit Use(Handle h) : Use(dev(h)) {}
    explicit Use(Device& d) : Locked(*d.client), d(d) {
        if (c.context != d.context) {
            auto* k = c.command<ContextCmd>(Op::Context);
            k->id = d.context;
            k->end = 0;
            c.push();
            c.context = d.context;
        }
    }
    template <typename T>
    T& add(Op op, u32 extra = 0) { return *c.command<T>(op, extra); }
    void object(Op op, u32 id, u32 value = 0) {
        auto& k = add<ObjectCmd>(op);
        k.id = id, k.value = value;
        c.push();
    }
};

// ---- buffers and textures ----

struct MipInfo { UINT w, h, d, pw, ph, pd; };
struct Data { const void* memory; UINT row, slice; };
struct CreateResourceArgs {  // D3D11DDIARG_CREATERESOURCE
    const MipInfo* mips;
    const Data* data;
    UINT dimension, usage, bind, map, misc, format, samples, quality, levels, layers;
    void* primary;
    UINT stride;
};
enum { kBuffer = 1, kTexture1D, kTexture2D, kTexture3D, kCube, kBufferEx };
enum { kDynamic = 2, kStaging = 3 };

void copy_rows(Client* c, u8* to, u32 to_row, u32 to_slice, const u8* from, u32 from_row, u32 from_slice, u32 bytes, u32 rows, u32 slices) {
    for (u32 z = 0; z < slices; ++z, to += to_slice, from += from_slice) {
        if (to_row == from_row && bytes == to_row) {
            const size_t total = size_t(bytes) * rows;
            if (c && total <= 0xFFFFFFFFu) c->fast_copy(to, from, u32(total));
            else memcpy(to, from, total);
            continue;
        }
        for (u32 y = 0; y < rows; ++y) memcpy(to + size_t(y) * to_row, from + size_t(y) * from_row, bytes);
    }
}

struct Box {
    INT left, top, front, right, bottom, back;
    Box half() const { return {left / 2, top / 2, front, right / 2, bottom / 2, back}; }  // where the colour of NV12 is
};

void transfer(Use& u, Op op, const Resource& image, u32 sub, u32 x, u32 y, u32 z, u32 w, u32 h, u32 d, Place at, u32 row, u32 slice) {
    auto& k = u.add<TransferCmd>(op);
    k.image = image.id;
    k.mip = sub % image.mips;
    k.layer = sub / image.mips;
    k.x = x, k.y = y, k.z = z, k.w = w, k.h = h, k.d = d;
    k.at = at;
    k.row_pitch = row, k.slice_pitch = slice;
    u.c.push();
}

// Memory for texels: Vulkan wants the offset to be a multiple of their size.
Slice take_texels(Client& c, u32 size, u32 bytes, u32& skip) {
    Slice s = c.take(size + (bytes == 12 ? 12 : 0), Upload);
    skip = bytes == 12 ? (12 - s.offset % 12) % 12 : 0;
    return s;
}

void upload(Use& u, const Resource& r, u32 sub, const Box* box, const void* data, u32 row, u32 slice) {
    if (r.planar()) {
        auto p = r.part(sub % r.mips);
        Box all{0, 0, 0, INT(p.w), INT(p.h), 1};
        if (!box) box = &all;
        if (box->right <= box->left || box->bottom <= box->top) return;
        const Box half = box->half();
        upload(u, r.plane(false), sub, box, data, row, slice);
        return upload(u, r.plane(true), sub, &half, static_cast<const u8*>(data) + size_t(row) * u32(box->bottom - box->top), row, slice);
    }
    auto f = format_info(r.format);
    auto p = r.part(sub % r.mips);
    Box b = box ? *box : Box{0, 0, 0, INT(p.w), INT(p.h), INT(p.d)};
    if (b.right <= b.left || b.bottom <= b.top || b.back <= b.front) return;
    u32 w = u32(b.right - b.left), h = u32(b.bottom - b.top), d = u32(b.back - b.front);
    u32 bytes = (w + f.block - 1) / f.block * f.bytes, rows = (h + f.block - 1) / f.block, skip;
    Slice s = take_texels(u.c, bytes * rows * d, f.bytes, skip);
    if (!s) return u.d.error(E_OUTOFMEMORY);
    copy_rows(&u.c, u.c.at(s) + skip, bytes, bytes * rows, static_cast<const u8*>(data), row, slice, bytes, rows, d);
    transfer(u, Op::ImageUpload, r, sub, u32(b.left), u32(b.top), u32(b.front), w, h, d, s.place(skip), bytes, bytes * rows);
    u.c.give(s);
}

void move_buffer(Use& u, Resource& r) {
    auto& k = u.add<BufferCmd>(Op::MoveBuffer);
    k.id = r.id;
    k.at = r.memory.place();
    u.c.push();
}

struct AllocationInfo { UINT handle; const void* memory; void* data; UINT size, source, flags; };
struct AllocateArgs { const void* data; UINT size; HANDLE resource; UINT kernel_resource, count; AllocationInfo* infos; };
}  // namespace
// A texture that processes share, whoever made it. Each process draws to an image of its own on the GPU, and what all see is
// the kernel's memory, in WARP's layout. The image goes to the memory with a flush or a present, and the memory to the image when
// it has become newer (SharedTail). Another device of this process that opens the texture gets the same image: all its devices
// draw through one Vulkan process, in the order of their calls. The client has the list, under its lock.
struct SharedImage {
    u64 key;                // SharedTail::id
    std::vector<u8*> seen;  // where this process sees the memory; a 32-bit one elsewhere each time it opens the texture
    u32 id, width, height, pitch;
    u32 tail;     // where the SharedTail is
    u32 changes;  // what it said when the memory and the image were the same
    bool drawn;   // the image is newer than the memory
    bool shown;   // a buffer of a swap chain: others look at it after a present, not after each flush
    volatile SharedTail& state() const { return *reinterpret_cast<volatile SharedTail*>(seen.back() + tail); }
};
namespace {
SharedImage* shared_image(Client& c, u64 key) {
    for (auto* s : c.shared) if (s->key == key) return s;
    return nullptr;
}
SharedImage* shared_image(const Resource& r) { return !r.buffer && r.surface ? r.surface->image : nullptr; }

// Before the GPU reads a texture or draws to a part of it. A texture that only this process has costs nothing here.
void refresh(Use& u, const Resource& r) {
    if (r.surface && r.surface->newer) {
        r.surface->newer = false;
        transfer(u, Op::ImageUpload, r, 0, 0, 0, 0, r.width, r.height, 1, r.surface->memory.place(), r.surface->pitch, r.surface->pitch * r.height);
        return;
    }
    auto* s = shared_image(r);
    if (!s || s->drawn) return;
    // In this order: what stops drawing in between has counted a change before.
    const bool drawing = __atomic_load_n(&s->state().drawing, __ATOMIC_SEQ_CST);
    const u32 now = __atomic_load_n(&s->state().changes, __ATOMIC_SEQ_CST);
    if (now == s->changes && !drawing) return;
    s->changes = now;
    upload(u, r, 0, nullptr, s->seen.back(), s->pitch, s->pitch * s->height);
}
// Before a command that draws to it, all or a part.
void draws_to(Use& u, const Resource& r, bool all = false) {
    if (!all) refresh(u, r);
    else if (r.surface) r.surface->newer = false;
    if (auto* s = shared_image(r)) s->drawn = true;
}
void draws_to(Use& u, Handle view, bool all = false) {
    if (view.p) draws_to(u, *static_cast<ViewObject*>(view.p)->of, all);
}
// Before a draw, or a dispatch.
void use_bound(Use& u, bool compute) {
    for (auto& b : *u.d.bound) {
        if ((b.where == ReadByCompute || b.where == ComputeUav) != compute) continue;
        b.where <= ReadByCompute ? refresh(u, *b.r) : draws_to(u, *b.r);
    }
}
void unbind(Device& d, u32 where, u32 start, u32 n) {
    if (!d.bound->empty()) std::erase_if(*d.bound, [&](auto& b) { return b.where == where && b.slot - start < n; });
}
void bind(Device& d, u32 where, u32 slot, Handle view) {
    auto* r = view.p ? static_cast<ViewObject*>(view.p)->of : nullptr;
    if (r && (r->presents || shared_image(*r))) d.bound->push_back({r, where, slot});
}

// Copies these images to where the other processes see them, and waits until they are there.
bool publish(Use& u, SharedImage* const* list, size_t n) {
    std::vector<Slice> to;
    for (size_t i = 0; i < n; ++i) {
        auto& s = *list[i];
        const u32 size = s.pitch * s.height;
        if (!i && u.d.frame.size < size) u.c.give(u.d.frame), u.d.frame = u.c.take(size, Readback);
        Slice at = i ? u.c.take(size, Readback) : u.d.frame;
        if (!at) break;
        auto& k = u.add<PresentCmd>(Op::Present);
        k.image = s.id, k.layer = 0, k.to = at.place(), k.pitch = s.pitch, k.width = s.width, k.height = s.height;
        u.c.push();
        to.push_back(at);
    }
    const bool there = !to.empty() && u.c.wait(u.c.serial()) && !u.c.lost();
    for (size_t i = 0; i < to.size(); ++i) {
        auto& s = *list[i];
        if (there) {
            u.c.fast_copy(s.seen.back(), u.c.at(to[i]), s.pitch * s.height);
            s.changes = __atomic_add_fetch(&s.state().changes, 1, __ATOMIC_ACQ_REL);
            s.drawn = false;
        }
        if (i) u.c.give(to[i]);
    }
    return there && to.size() == n;
}
// Whether other processes may look at the memory once this one has flushed. Not at a swap chain's buffers: those are theirs with a
// present. And not at a texture that one device of this process has made for another, which has the image itself: so Start gets
// its moving ring, 30 times a second. Should another process open that later, it sees it from the next flush on.
bool for_others(const SharedImage& s) { return !s.shown && (s.seen.size() < 2 || s.state().outside); }
// With a flush: from then on others may count on what has been drawn, and they are not made to wait for the GPU by anybody.
void publish_drawn(Use& u) {
    std::vector<SharedImage*> list;
    for (auto* s : u.c.shared)
        if (s->drawn && for_others(*s)) list.push_back(s);
    if (!list.empty()) publish(u, list.data(), list.size());
}

HRESULT lock_shared(Device& d, Surface& s) {
    struct { UINT allocation, data, pages; const UINT* list; void* memory; UINT flags; } lock{s.allocation, 0, 0, nullptr, nullptr, 0};
    HRESULT e = reinterpret_cast<HRESULT (*)(HANDLE, void*)>(d.kernel[7])(d.runtime.p, &lock);
    s.shared = static_cast<u8*>(lock.memory);
    return e >= 0 && !s.shared ? E_OUTOFMEMORY : e;
}
u32 shared_size(u32 pitch, u32 height) { return pitch * ((height + 1) & ~1u); }  // WARP rounds the height up as well
// The entry for the texture that this surface is: a new one, without an image, if this process does not have it yet.
SharedImage* share_image(Client& c, Surface& to, const Resource& r, u32 size) {
    const u32 tail = u32(shared_tail_at(size));
    // A kernel from before this driver (the image can be newer than the app) has a page free there, with noughts: then this process
    // knows its own textures by their place, and what others draw is not seen.
    const u64 id = reinterpret_cast<SharedTail*>(to.shared + tail)->id, key = id ? id : u64(reinterpret_cast<uintptr_t>(to.shared));
    auto* s = shared_image(c, key);
    if (!s) {
        s = new SharedImage{key, {}, 0, r.width, r.height, to.pitch, tail, 0, false, false};
        c.shared.push_back(s);
    }
    s->seen.push_back(to.shared);
    if (s->seen.size() == 1) s->changes = __atomic_load_n(&s->state().changes, __ATOMIC_ACQUIRE);
    return to.image = s;
}
// What dwm.exe opens: it draws with WARP, so the kernel gets the description that d3d10warp.dll gives of a texture of its
// own, and memory of the kernel's in WARP's layout, line after line.
HRESULT make_shared(Device& d, Resource& r, HANDLE runtime, UINT bind) {
    auto* s = new Surface;
    s->pitch = ((r.width + 1) & ~1u) * 4;  // WARP computes this itself, from an even width and height, and ignores ours
    s->resource = runtime;
    UINT what[24] = {3, r.width, r.height, 1, r.format, s->pitch, shared_size(s->pitch, r.height), 1, 1, 0, bind, 1};
    what[22] = 0x80;
    AllocationInfo info{0, nullptr, what, sizeof what, 0, 0};
    AllocateArgs al{nullptr, 0, runtime, 0, 1, &info};
    HRESULT e = reinterpret_cast<HRESULT (*)(HANDLE, AllocateArgs*)>(d.kernel[0])(d.runtime.p, &al);
    if (e >= 0) {
        s->allocation = info.handle;
        e = lock_shared(d, *s);
    }
    if (e < 0) say("[pntd3d] no shared texture %ux%u: %08x", r.width, r.height, unsigned(e));
    r.surface = s;  // also after a failure: the runtime destroys the resource, and that frees the allocation
    return e;
}

// Memory the kernel can show, and the kernel's object for it.
HRESULT make_surface(Device& d, Resource& r, HANDLE runtime) {
    auto* s = new Surface;
    s->pitch = r.width * 4;
    s->resource = runtime;
    {
        Use u(d);
        s->memory = u.c.take(s->pitch * r.height, Readback);
    }
    HRESULT e = E_OUTOFMEMORY;
    if (s->memory) {
        UINT what[8] = {0, r.width, r.height, 1, r.format, s->pitch, s->pitch * r.height, 1};  // as the kernel's Object::what
        AllocationInfo info{0, d.client->at(s->memory), what, sizeof what, 0, 0};
        AllocateArgs al{nullptr, 0, runtime, 0, 1, &info};
        e = reinterpret_cast<HRESULT (*)(HANDLE, AllocateArgs*)>(d.kernel[0])(d.runtime.p, &al);
        s->allocation = info.handle;
        if (e < 0) Use(d).c.give(s->memory);
    }
    if (e < 0) {
        say("[pntd3d] no allocation to present: %08x", unsigned(e));
        delete s;
        return e;
    }
    r.surface = s;
    return S_OK;
}

SIZE_T size_resource(Handle, const CreateResourceArgs*) { return sizeof(Resource); }
void create_resource_in(Use& u, const CreateResourceArgs* a, Handle to) {
    auto& r = *static_cast<Resource*>(to.p);
    memset(&r, 0, sizeof r);
    r.buffer = a->dimension == kBuffer || a->dimension == kBufferEx;
    r.staging = a->usage == kStaging;
    r.usage = u8(a->usage);
    r.format = a->format;
    r.width = a->mips[0].w;
    r.height = r.buffer ? 1 : max_u(1, a->mips[0].h);
    r.depth = r.buffer ? 1 : max_u(1, a->mips[0].d);
    r.mips = max_u(1, a->levels);
    r.layers = max_u(1, a->layers);
    r.samples = max_u(1, a->samples);
    r.bind = (a->bind & 0x7F) | (a->bind & 0x100 ? 0x80 : 0);  // here 0x80 is PRESENT and 0x100 unordered access
    r.presents = !r.buffer && (a->bind & 0x80);
    r.stride = a->stride;
    r.dimension = a->dimension;
    if (r.buffer) {
        r.bytes = r.width;
        r.id = u.c.new_id(Buffers);
        r.memory = u.c.take((r.bytes + 15) & ~15u, r.staging ? Readback : Upload);
        if (!r.memory) return u.d.error(E_OUTOFMEMORY);
        if (a->data) memcpy(u.c.at(r.memory), a->data[0].memory, r.bytes);
        else memset(u.c.at(r.memory), 0, r.bytes);
        auto& k = u.add<BufferCmd>(Op::CreateBuffer);
        k.id = r.id, k.size_bytes = r.bytes, k.at = r.memory.place(), k.bind = r.bind, k.stride = r.stride;
        u.c.push();
        return;
    }
    if (r.dimension == kCube) r.layers = max_u(r.layers, 6);
    if (r.staging) {
        r.bytes = r.linear_size();
        r.memory = u.c.take(r.bytes + 16, Readback);
        if (!r.memory) return u.d.error(E_OUTOFMEMORY);
        if (a->data)
            for (u32 s = 0; s < r.mips * r.layers; ++s) {
                auto p = r.linear(s);
                copy_rows(&u.c, u.c.at(r.memory) + p.offset, p.row, p.slice, static_cast<const u8*>(a->data[s].memory), a->data[s].row, a->data[s].slice, p.row, p.slice / p.row, p.d);
            }
        return;
    }
    r.id = u.c.new_id(Images);
    if (r.planar()) r.colour = u.c.new_id(Images);
    for (int i = 0; i < (r.planar() ? 2 : 1); ++i) {
        const Resource of = r.planar() ? r.plane(i) : r;
        auto& k = u.add<ImageCmd>(Op::CreateImage);
        k.id = of.id, k.format = of.format;
        k.dimension = r.dimension == kTexture1D ? 1 : r.dimension == kTexture3D ? 3 : 2;
        k.width = of.width, k.height = of.height, k.depth = r.depth, k.mips = r.mips, k.layers = r.layers, k.samples = r.samples;
        k.bind = r.bind | (a->misc & 1 ? 0x28 : 0);
        k.misc = r.dimension == kCube ? 4 : 0;
        u.c.push();
    }
    if (a->data && r.samples == 1)
        for (u32 s = 0; s < r.mips * r.layers; ++s) upload(u, r, s, nullptr, a->data[s].memory, a->data[s].row, a->data[s].slice);
}
void create_resource(Handle h, const CreateResourceArgs* a, Handle to, Handle runtime) {
    {
        Use u(h);
        create_resource_in(u, a, to);
    }
    auto& r = *static_cast<Resource*>(to.p);
    // What is shared (2, or one of the later kinds) or shown has to be known to the kernel.
    if (a->misc & 2) {
        if (r.buffer || format_info(r.format).bytes != 4 || r.mips * r.layers * r.samples * r.depth != 1) {
            say("[pntd3d] unsupported shared resource: buf=%d fmt=%u mips=%u layers=%u samples=%u depth=%u",
                int(r.buffer), r.format, r.mips, r.layers, r.samples, r.depth);
            dev(h).error(E_NOTIMPL);
        } else if (HRESULT e = make_shared(dev(h), r, runtime.p, a->bind); e < 0) dev(h).error(e);
        else {
            Use u(h);
            auto* s = share_image(u.c, *r.surface, r, shared_size(r.surface->pitch, r.height));
            s->id = r.id;
            s->drawn = a->data != nullptr;
            s->shown = a->bind & 0x80;
        }
    }
}
struct OpenInfo { UINT allocation; const void* data; UINT size; };
struct OpenArgs { UINT count; const OpenInfo* infos; UINT kernel_resource; const void* data; UINT size; };
SIZE_T size_opened(Handle, const OpenArgs*) { return sizeof(Resource); }
void open_resource(Handle h, const OpenArgs* a, Handle to, Handle runtime) {
    auto& r = *static_cast<Resource*>(to.p);
    memset(&r, 0, sizeof r);
    const UINT* what = a->count == 1 && a->infos->size >= 24 * 4 ? static_cast<const UINT*>(a->infos->data) : nullptr;
    // The kernel gives the description by who made it, WARP or this driver, and the memory is as large as it says.
    const auto f = format_info(what ? what[4] : 0);
    if (!what || what[0] != 3 || !what[1] || !what[2] || what[3] != 1 || what[7] != 1 || what[8] != 1 || !f.bytes || f.block != 1 ||
        what[5] < u64(what[1]) * f.bytes || u64(what[5]) * what[2] > what[6]) {
        say("[pntd3d] a shared texture of this kind cannot be opened: format %u, %u levels", what ? what[4] : 0, what ? what[7] : 0);
        return dev(h).error(E_NOTIMPL);
    }
    r.width = what[1], r.height = what[2], r.format = what[4], r.dimension = kTexture2D;
    r.depth = r.mips = r.layers = r.samples = 1;
    r.bind = (what[10] & 0x7F) | (what[10] & 0x100 ? 0x80 : 0);
    r.surface = new Surface;
    r.surface->pitch = what[5], r.surface->resource = runtime.p, r.surface->allocation = a->infos->allocation;
    if (HRESULT e = lock_shared(dev(h), *r.surface); e < 0) {
        say("[pntd3d] a shared texture %ux%u cannot be opened: %08x", r.width, r.height, unsigned(e));
        return dev(h).error(e);
    }
    Use u(h);
    auto* s = share_image(u.c, *r.surface, r, what[6]);
    if (!s->id) {  // another process has made it
        s->id = u.c.new_id(Images);
        --s->changes;  // nothing is in the image yet
        auto& k = u.add<ImageCmd>(Op::CreateImage);
        k.id = s->id, k.format = r.format, k.dimension = 2;
        k.width = r.width, k.height = r.height, k.depth = k.mips = k.layers = k.samples = 1;
        k.bind = r.bind | 8;  // a shader resource, whatever else
        k.misc = 0;
        u.c.push();
    }
    r.id = s->id;
}
void destroy_resource(Handle h, Handle o) {
    auto& r = *static_cast<Resource*>(o.p);
    UINT allocation = 0;
    HANDLE resource = nullptr;
    {
        Use u(h);
        for (auto& s : u.d.streams)
            if (s == &r) s = nullptr;
        if (u.d.vertices == &r) u.d.vertices = nullptr;
        std::erase_if(*u.d.bound, [&](auto& b) { return b.r == &r; });
        u.c.give(r.written);
        if (auto* s = shared_image(r)) {
            auto at = std::find(s->seen.begin(), s->seen.end(), r.surface->shared);
            if (at != s->seen.end()) s->seen.erase(at);
            if (!s->seen.empty()) r.id = 0;  // another device still has it
            else std::erase(u.c.shared, s), delete s;
        }
        if (r.id) {
            u.object(r.buffer ? Op::DestroyBuffer : Op::DestroyImage, r.id);
            u.c.free_id(r.buffer ? Buffers : Images, r.id);
        }
        if (r.colour) u.object(Op::DestroyImage, r.colour), u.c.free_id(Images, r.colour);
        u.c.give(r.memory);
        if (r.surface) {
            u.c.give(r.surface->memory);
            allocation = r.surface->allocation;
            resource = r.surface->resource;
            delete r.surface;
        }
        r.id = 0;
    }
    if (allocation) {
        struct { HANDLE resource; UINT count; const UINT* list; } a{resource, resource ? 0u : 1u, resource ? nullptr : &allocation};
        // With a resource there must be no list, not even an empty one, or Direct3D refuses it and the memory stays.
        reinterpret_cast<HRESULT (*)(HANDLE, const void*)>(dev(h).kernel[1])(dev(h).runtime.p, &a);
    }
}

struct Mapped { void* data; UINT row, slice; };

void map(Handle h, Handle o, UINT sub, UINT type, UINT flags, Mapped* m) {
    Use u(h);
    auto& r = *static_cast<Resource*>(o.p);
    if (type == 4 || (!r.staging && type != 5)) {  // WRITE_DISCARD: another piece of memory
        if (!r.staging) {
            Slice s = u.c.take(r.buffer ? (r.bytes + 15) & ~15u : r.linear_size() + 16, Upload);
            if (!s) return u.d.error(E_OUTOFMEMORY);
            u.c.give(r.memory);
            r.memory = s;
            if (r.buffer) move_buffer(u, r);
        }
    } else if (r.staging) {
        if (!u.c.done(r.busy) || r.busy == u.c.serial()) {
            if (flags & 0x100000) {  // DONOTWAIT
                if (r.busy == u.c.serial()) u.c.flush();
                if (!u.c.poll(r.busy)) return u.c.lost() ? void(u.d.removed()) : u.d.error(kStillDrawing);
            }
            if (!u.c.wait(r.busy)) return void(u.d.removed());
        }
    }
    u8* p = u.c.at(r.memory);
    if (r.buffer) {
        *m = {p, r.bytes, r.bytes};
        return;
    }
    auto q = r.linear(sub);
    r.mapped = sub;
    *m = {p + q.offset, q.row, q.slice};
}
void unmap(Handle h, Handle o, UINT sub) {
    auto& r = *static_cast<Resource*>(o.p);
    if (r.buffer || r.staging) return;
    Use u(h);  // a dynamic texture
    auto p = r.linear(sub);
    draws_to(u, r, true);
    if (r.planar()) {
        transfer(u, Op::ImageUpload, r.plane(false), sub, 0, 0, 0, p.w, p.h, 1, r.memory.place(p.offset), p.row, p.row * p.h);
        transfer(u, Op::ImageUpload, r.plane(true), sub, 0, 0, 0, p.w / 2, p.h / 2, 1, r.memory.place(p.offset + p.row * p.h), p.row, p.row * (p.h / 2));
        return;
    }
    transfer(u, Op::ImageUpload, r, sub, 0, 0, 0, p.w, p.h, p.d, r.memory.place(p.offset), p.row, p.slice);
}
BOOL staging_busy(Handle h, Handle o) {
    Use u(h);
    auto& r = *static_cast<Resource*>(o.p);
    return r.busy == u.c.serial() || !(u.c.poll(r.busy) || u.c.lost());
}

void copy_buffer(Use& u, Resource& to, u32 at, const Resource* from, u32 from_at, Place place, u32 bytes) {
    auto& k = u.add<CopyBufferCmd>(Op::CopyBuffer);
    k.to = to.id, k.to_offset = at, k.from = from ? from->id : 0, k.from_offset = from_at, k.bytes = bytes, k.place = place;
    u.c.push();
    to.gpu_writes = true;
    to.busy = u.c.serial();
    if (from) const_cast<Resource*>(from)->busy = u.c.serial();
}

void update(Handle h, Handle o, UINT sub, const Box* box, const void* data, UINT row, UINT slice) {
    Use u(h);
    auto& r = *static_cast<Resource*>(o.p);
    if (!r.buffer) {
        draws_to(u, r, !box);
        return upload(u, r, sub, box, data, row, slice);
    }
    u32 at = box ? u32(box->left) : 0, end = box ? min_u(u32(box->right), r.bytes) : r.bytes;
    if (end <= at) return;
    bool all = at == 0 && end == r.bytes, shared = r.bind & 0x90;  // the GPU writes there: views may have its address
    if (!shared && (all || (!r.gpu_writes && r.bytes <= 65536))) {
        // Drawing goes on undisturbed when the buffer moves to memory with the new contents.
        Slice s = u.c.take((r.bytes + 15) & ~15u, Upload);
        if (!s) return u.d.error(E_OUTOFMEMORY);
        u8* p = u.c.at(s);
        if (!all) memcpy(p, u.c.at(r.memory), r.bytes);
        memcpy(p + at, data, end - at);
        u.c.give(r.memory);
        r.memory = s;
        r.gpu_writes = false;
        move_buffer(u, r);
        return;
    }
    Slice s = u.c.take(end - at, Upload);
    if (!s) return u.d.error(E_OUTOFMEMORY);
    memcpy(u.c.at(s), data, end - at);
    copy_buffer(u, r, at, nullptr, 0, s.place(), end - at);
    u.c.give(s);
}

// A box of a texture to another. `colour`: the second image of NV12, whose box and place this is then.
void copy_box(Use& u, Resource& to, u32 to_sub, u32 x, u32 y, u32 z, Resource& from, u32 from_sub, const Box& b, bool colour) {
    const u32 w = u32(b.right - b.left), h = u32(b.bottom - b.top), d = u32(b.back - b.front);
    const bool planar = from.planar() && to.planar();
    const auto f = format_info(colour ? u32(kColour) : from.format);
    auto offset = [&](const Resource& r, u32 sub, u32 x, u32 y, u32 z, Resource::Part& q) {
        auto f = format_info(colour ? u32(kColour) : r.format);
        q = r.linear(sub);
        return q.offset + (colour ? q.row * q.h : 0) + z * q.slice + y / f.block * q.row + x / f.block * f.bytes;
    };
    // How far it is from slice to slice: the server takes as much memory as this for each.
    auto slice = [&](const Resource::Part& q) { return planar ? q.row * h : q.slice; };
    Resource::Part q;
    if (to.staging && from.staging) {
        u.c.wait(from.busy);
        u.c.wait(to.busy);
        Resource::Part r;
        u32 at = offset(from, from_sub, u32(b.left), u32(b.top), u32(b.front), q), dst = offset(to, to_sub, x, y, z, r);
        const u32 bytes = (w + f.block - 1) / f.block * f.bytes, rows = (h + f.block - 1) / f.block;
        const u8* source = u.c.at(from.memory) + at;
        std::vector<u8> copy;
        if (&to == &from) copy.assign(source, source + (d - 1) * q.slice + (rows - 1) * q.row + bytes), source = copy.data();  // the parts may overlap
        copy_rows(&u.c, u.c.at(to.memory) + dst, r.row, r.slice, source, q.row, q.slice, bytes, rows, d);
    } else if (to.staging) {
        u32 at = offset(to, to_sub, x, y, z, q);
        transfer(u, Op::ImageReadback, planar ? from.plane(colour) : from, from_sub, u32(b.left), u32(b.top), u32(b.front), w, h, d, to.memory.place(at), q.row, slice(q));
        to.busy = u.c.serial();
    } else if (from.staging) {
        u32 at = offset(from, from_sub, u32(b.left), u32(b.top), u32(b.front), q);
        transfer(u, Op::ImageUpload, planar ? to.plane(colour) : to, to_sub, x, y, z, w, h, d, from.memory.place(at), q.row, slice(q));
        from.busy = u.c.serial();
    } else {
        auto& k = u.add<CopyImageCmd>(Op::CopyImage);
        k.to = colour ? to.colour : to.id, k.to_mip = to_sub % to.mips, k.to_layer = to_sub / to.mips, k.x = x, k.y = y, k.z = z;
        k.from = colour ? from.colour : from.id, k.from_mip = from_sub % from.mips, k.from_layer = from_sub / from.mips;
        k.fx = u32(b.left), k.fy = u32(b.top), k.fz = u32(b.front), k.w = w, k.h = h, k.d = d, k.format = 0;
        u.c.push();
    }
}
void copy_part(Use& u, Resource& to, u32 to_sub, u32 x, u32 y, u32 z, Resource& from, u32 from_sub, const Box* box) {
    if (to.buffer) {
        u32 a = box ? u32(box->left) : 0, b = box ? u32(box->right) : from.bytes;
        b = min_u(b, from.bytes);
        if (b > a && x < to.bytes) copy_buffer(u, to, x, &from, a, {}, min_u(b - a, to.bytes - x));
        return;
    }
    auto p = from.part(from_sub % from.mips);
    Box b = box ? *box : Box{0, 0, 0, INT(p.w), INT(p.h), INT(p.d)};
    if (b.right <= b.left || b.bottom <= b.top || b.back <= b.front) return;
    refresh(u, from);
    draws_to(u, to);
    copy_box(u, to, to_sub, x, y, z, from, from_sub, b, false);
    if (from.planar() && to.planar()) copy_box(u, to, to_sub, x / 2, y / 2, z, from, from_sub, b.half(), true);
}
void copy_region(Handle h, Handle to, UINT to_sub, UINT x, UINT y, UINT z, Handle from, UINT from_sub, const Box* box) {
    Use u(h);
    copy_part(u, *static_cast<Resource*>(to.p), to_sub, x, y, z, *static_cast<Resource*>(from.p), from_sub, box);
}
void copy(Handle h, Handle to, Handle from) {
    Use u(h);
    auto &t = *static_cast<Resource*>(to.p), &f = *static_cast<Resource*>(from.p);
    for (u32 s = 0, n = t.buffer ? 1 : t.mips * t.layers; s < n; ++s) copy_part(u, t, s, 0, 0, 0, f, s, nullptr);
}
void resolve(Handle h, Handle to, UINT to_sub, Handle from, UINT from_sub, UINT format) {
    Use u(h);
    auto &t = *static_cast<Resource*>(to.p), &f = *static_cast<Resource*>(from.p);
    draws_to(u, t);
    auto& k = u.add<CopyImageCmd>(Op::Resolve);
    memset(static_cast<void*>(&k.to), 0, sizeof k - sizeof(Command));
    k.to = t.id, k.to_mip = to_sub % t.mips, k.to_layer = to_sub / t.mips;
    k.from = f.id, k.from_mip = from_sub % f.mips, k.from_layer = from_sub / f.mips, k.format = format;
    u.c.push();
}

// ---- views ----

struct ViewArgs {  // D3D11DDIARG_CREATESHADERRESOURCEVIEW and the others
    Handle resource;
    UINT format, dimension;
    UINT v[4];
};

void create_view(Use& u, ViewKind kind, const ViewArgs* a, const UINT* v, void* to) {
    auto& o = *static_cast<ViewObject*>(to);
    memset(static_cast<void*>(&o), 0, sizeof o);
    auto& r = *static_cast<Resource*>(a->resource.p);
    o.of = &r;
    o.kind = kind;
    o.id = u.c.new_id(Views);
    ViewCmd k{};
    k.id = o.id, k.resource = r.id, k.kind = kind, k.format = a->format, k.mips = 1;
    if (r.planar() && format_info(a->format).bytes == 2) k.resource = r.colour;
    enum { DBuffer = 1, D1, D2, D2MS, D3, DCube, D1A, D2A, D2MSA, DCubeA };
    bool ms = r.samples > 1;
    switch (a->dimension) {
    case kBuffer:
    case kBufferEx:
        k.dimension = DBuffer, k.first = v[0], k.count = v[1];
        if (a->dimension == kBufferEx || kind == ViewKind::Uav) k.flags = v[2];
        break;
    case kTexture3D:
        if (kind == ViewKind::Texture) k.dimension = D3, k.mip = v[0], k.mips = v[1];
        else k.dimension = kind == ViewKind::Uav ? D3 : D2A, k.mip = v[0], k.first = v[1], k.count = v[2];
        break;
    case kCube:
        if (kind == ViewKind::Texture) {
            k.mip = v[0], k.mips = v[1], k.first = v[2], k.count = max_u(1, v[3]) * 6;
            k.dimension = v[3] > 1 ? DCubeA : DCube;
            break;
        }
        [[fallthrough]];
    default: {
        bool one = a->dimension == kTexture1D;
        k.mip = v[0], k.first = v[1];
        if (kind == ViewKind::Texture) k.mips = v[2], k.count = v[3];
        else k.count = v[2];
        bool array = k.count > 1;
        k.dimension = one ? (array ? D1A : D1) : ms ? (array ? D2MSA : D2MS) : array ? D2A : D2;
    }
    }
    if (!r.buffer) {
        if (k.mips > r.mips - min_u(k.mip, r.mips)) k.mips = r.mips - min_u(k.mip, r.mips);
        u32 all = r.dimension == kTexture3D ? max_u(1, r.depth >> k.mip) : r.layers;
        if (k.count > all - min_u(k.first, all)) k.count = all - min_u(k.first, all);
    }
    if (kind == ViewKind::Uav && r.buffer && (k.flags & 6)) {  // a hidden counter
        o.counter = u.c.take(256, Upload);
        if (o.counter) *reinterpret_cast<u32*>(u.c.at(o.counter)) = 0, k.counter = o.counter.place();
    }
    auto& c = u.add<ViewCmd>(Op::CreateView);
    k.op = c.op, k.size = c.size;
    c = k;
    u.c.push();
}
SIZE_T size_view(Handle, const void*) { return sizeof(ViewObject); }
template <ViewKind K>
void create_view(Handle h, const ViewArgs* a, Handle to, Handle) {
    Use u(h);
    create_view(u, K, a, a->v + (K == ViewKind::Depth ? 1 : 0), to.p);  // a depth view has flags first
}
void destroy_view(Handle h, Handle o) {
    Use u(h);
    auto& v = *static_cast<ViewObject*>(o.p);
    u.object(Op::DestroyView, v.id);
    u.c.free_id(Views, v.id);
    u.c.give(v.counter);
}

// ---- state objects ----

SIZE_T size_small(Handle, const void*) { return sizeof(Numbered); }
template <Table T, Op O>
void destroy_small(Handle h, Handle o) {
    Use u(h);
    u32 id = static_cast<Numbered*>(o.p)->id;
    u.object(O, id);
    if (T != Layouts) u.c.free_id(T, id);
}
u32 id_of(Handle h) { return h.p ? static_cast<Numbered*>(h.p)->id : 0; }
static_assert(offsetof(ViewObject, id) == 0 && offsetof(Resource, id) == 0);

struct ElementArgs { UINT slot, offset, format, per_instance, step, reg; };
struct LayoutArgs { const ElementArgs* elements; UINT count; };
void create_layout(Handle h, const LayoutArgs* a, Handle to, Handle) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Layouts);
    auto& k = u.add<LayoutCmd>(Op::CreateLayout, a->count * sizeof(LayoutElement));
    k.id = id, k.count = a->count;
    static_assert(sizeof(ElementArgs) == sizeof(LayoutElement));
    memcpy(static_cast<void*>(&k + 1), a->elements, a->count * sizeof(LayoutElement));
    u.c.push();
}
struct TargetBlendArgs { BOOL enable; UINT src, dst, op, src_alpha, dst_alpha, op_alpha; u8 mask; };
struct TargetBlendArgs1 { BOOL enable, logic; UINT src, dst, op, src_alpha, dst_alpha, op_alpha, logic_op; u8 mask; };  // logic: caps() says no to it
template <typename T>
struct BlendArgs { BOOL coverage, independent; T target[8]; };
static_assert(sizeof(BlendArgs<TargetBlendArgs1>) == 0x148);
template <typename T>
void create_blend(Handle h, const BlendArgs<T>* a, Handle to, Handle) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Blends);
    auto& k = u.add<BlendCmd>(Op::CreateBlend);
    k.id = id, k.coverage = a->coverage;
    for (int i = 0; i < 8; ++i) {
        auto& t = a->target[a->independent ? i : 0];
        k.target[i] = {u32(t.enable), t.src, t.dst, t.op, t.src_alpha, t.dst_alpha, t.op_alpha, t.mask};
    }
    u.c.push();
}
struct DepthArgs { BOOL enable; UINT write, func; BOOL stencil, front_on, back_on; u8 read_mask, write_mask; StencilFace front, back; };
void create_depth(Handle h, const DepthArgs* a, Handle to, Handle) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Depths);
    auto& k = u.add<DepthCmd>(Op::CreateDepth);
    k.id = id, k.enable = a->enable, k.write = a->write, k.func = a->func, k.stencil = a->stencil, k.read_mask = a->read_mask, k.write_mask = a->write_mask;
    k.front = a->front, k.back = a->back;
    u.c.push();
}
struct RasterArgs { UINT fill, cull; BOOL ccw; INT bias; float clamp, slope; BOOL clip, scissor, multisample, line_aa; };
struct RasterArgs1 : RasterArgs { UINT samples; };
template <typename T>
void create_raster(Handle h, const T* a, Handle to, Handle) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Rasters);
    auto& k = u.add<RasterCmd>(Op::CreateRaster);
    k.id = id, k.samples = 0;
    static_assert(sizeof(RasterCmd) == sizeof(Command) + sizeof k.id + sizeof(RasterArgs1));
    memcpy(&k.fill, a, sizeof *a);
    u.c.push();
}
struct SamplerArgs { UINT filter, address[3]; float bias; UINT anisotropy, func; float border[4], min, max; };
void create_sampler(Handle h, const SamplerArgs* a, Handle to, Handle) {
    Use u(h);
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Samplers);
    auto& k = u.add<SamplerCmd>(Op::CreateSampler);
    k.id = id;
    memcpy(&k.filter, a, sizeof *a);
    u.c.push();
}

void send_shader(Use& u, u32 id, const UINT* code, const StreamEntry* so, u32 n, const UINT* strides, u32 stride_count, u32 raster) {
    auto& k = u.add<ShaderCmd>(Op::CreateShader, code[1] * 4 + n * sizeof(StreamEntry));
    k.id = id, k.words = code[1], k.so_count = n, k.raster_stream = raster;
    for (u32 i = 0; i < 4; ++i) k.so_stride[i] = i < stride_count ? strides[i] : 0;
    memcpy(static_cast<void*>(&k + 1), code, code[1] * 4);
    memcpy(reinterpret_cast<UINT*>(&k + 1) + code[1], so, n * sizeof(StreamEntry));
    u.c.push();
}
// What a shader needs that not every phone's GPU has (Lack). The code: version and kind, length, then instructions.
u32 needs_of(const UINT* code) {
    enum { CustomData = 53, FirstSystemInput = 96, LastOutput = 103, ClipDistance = 2, CullDistance = 3, Geometry = 2 };
    u32 needs = code[0] >> 16 == Geometry ? gpu::LacksGeometry : 0;
    for (u32 at = 2, n; at < code[1]; at += n) {
        const u32 op = code[at] & 0x7FF;
        n = op == CustomData ? (at + 1 < code[1] ? code[at + 1] : 0) : code[at] >> 24 & 0x7F;
        if (!n || n > code[1] - at) break;
        // The declarations of inputs and outputs with a system's meaning have it as their last word.
        if (op >= FirstSystemInput && op <= LastOutput && op != 98 && op != 101 && n > 2)
            if (u32 name = code[at + n - 1]; name == ClipDistance || name == CullDistance) needs |= gpu::LacksClips;
    }
    return needs;
}
SIZE_T size_shader(Handle, const UINT*, const void*) { return sizeof(Numbered); }
void create_shader(Handle h, const UINT* code, Handle to, Handle, const void*) {
    Use u(h);
    static_cast<Numbered*>(to.p)->id = 0;
    if (u.c.refuses(needs_of(code))) return void(u.d.removed());
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Shaders);
    send_shader(u, id, code, nullptr, 0, nullptr, 0, 0);
}
void create_compute_shader(Handle h, const UINT* code, Handle to, Handle) { create_shader(h, code, to, {}, nullptr); }
struct StreamArgs { UINT stream, slot, reg; u8 mask; };
struct GeometryArgs { const UINT* code; const StreamArgs* entries; UINT count; const UINT* strides; UINT stride_count, raster; };
SIZE_T size_geometry(Handle, const GeometryArgs*, const void*) { return sizeof(Numbered); }
void create_geometry(Handle h, const GeometryArgs* a, Handle to, Handle, const void*) {
    Use u(h);
    static_cast<Numbered*>(to.p)->id = 0;
    if (u.c.refuses(gpu::LacksStreamOut | (a->code ? needs_of(a->code) : 0))) return void(u.d.removed());
    u32 id = static_cast<Numbered*>(to.p)->id = u.c.new_id(Shaders);
    std::vector<StreamEntry> e;
    u32 at[4] = {};
    for (u32 i = 0; i < a->count; ++i) {
        auto& s = a->entries[i];
        u32 n = u32(__builtin_popcount(s.mask)), slot = s.slot & 3;
        if (s.reg != ~0u && n) e.push_back({u8(s.stream), u8(s.reg), u8(__builtin_ctz(s.mask)), u8(n), u8(slot), {}, at[slot]});
        at[slot] += n * 4;
    }
    UINT strides[4];
    for (u32 i = 0; i < 4; ++i) strides[i] = i < a->stride_count && a->strides && a->strides[i] ? a->strides[i] : at[i];
    static const UINT nothing[] = {0x00010040, 3, 0x0100003E};  // vs_4_0, ret: only the declaration matters
    send_shader(u, id, a->code ? a->code : nothing, e.data(), u32(e.size()), strides, 4, a->raster);
}

// ---- the pipeline's state ----

enum StageNumber { PS, VS, GS, HS, DS, CS };
static_assert(int(CS) == int(ReadByCompute));

template <StageNumber S>
void set_shader(Handle h, Handle o) { Use(h).object(Op::Shader, id_of(o), S); }
template <StageNumber S>
void set_shader_ifaces(Handle h, Handle o, UINT, const UINT*, const void*) { set_shader<S>(h, o); }

template <Op O, StageNumber S>
void set_slots(Handle h, UINT start, UINT n, const Handle* o) {
    if (!n) return;
    Use u(h);
    if constexpr (O == Op::Textures) {
        unbind(u.d, S, start, n);
        for (UINT i = 0; i < n; ++i) bind(u.d, S, start + i, o[i]);
    }
    auto& k = u.add<BindCmd>(O, n * 4);
    k.stage = S, k.start = start, k.count = n;
    auto* p = reinterpret_cast<u32*>(&k + 1);
    for (UINT i = 0; i < n; ++i) p[i] = id_of(o[i]);
    u.c.push();
}

// Direct3D 11.1: of each buffer the shader sees only a part. The numbers count constants of 16 bytes.
template <StageNumber S>
void set_constants(Handle h, UINT start, UINT n, const Handle* o, const UINT* first, const UINT*) {
    if (!first || !n) return set_slots<Op::Constants, S>(h, start, n, o);
    Use u(h);
    auto& k = u.add<BindCmd>(Op::ConstantRanges, n * 8);
    k.stage = S, k.start = start, k.count = n;
    auto* p = reinterpret_cast<u32*>(&k + 1);
    for (UINT i = 0; i < n; ++i) p[i] = id_of(o[i]), p[n + i] = o[i].p ? first[i] * 16 : 0;
    u.c.push();
}

void set_layout(Handle h, Handle o) { Use(h).object(Op::Layout, id_of(o)); }
void set_topology(Handle h, UINT t) { Use(h).object(Op::Topology, t); }
void set_raster(Handle h, Handle o) { Use(h).object(Op::Raster, id_of(o)); }
void set_depth(Handle h, Handle o, UINT ref) { Use(h).object(Op::DepthState, id_of(o), ref); }
void set_blend(Handle h, Handle o, const float* f, UINT mask) {
    Use u(h);
    auto& k = u.add<BlendStateCmd>(Op::Blend);
    k.id = id_of(o), k.mask = mask;
    for (int i = 0; i < 4; ++i) k.factor[i] = f ? f[i] : 1;
    u.c.push();
}
void set_vertex_buffers(Handle h, UINT start, UINT n, const Handle* o, const UINT* strides, const UINT* offsets) {
    if (!n) return;
    Use u(h);
    auto& k = u.add<VertexBuffersCmd>(Op::VertexBuffers, n * sizeof(VertexBuffer));
    k.start = start, k.count = n;
    auto* p = reinterpret_cast<VertexBuffer*>(&k + 1);
    for (UINT i = 0; i < n; ++i) p[i] = {id_of(o[i]), strides[i], offsets[i]};
    u.c.push();
    if (!start) u.d.vertices = static_cast<Resource*>(o[0].p), u.d.vertex_stride = strides[0], u.d.vertex_offset = offsets[0];
}
void set_index_buffer(Handle h, Handle o, UINT format, UINT offset) {
    Use u(h);
    auto& k = u.add<IndexBufferCmd>(Op::IndexBuffer);
    k.buffer = id_of(o), k.format = format, k.offset = offset;
    u.c.push();
}
void set_viewports(Handle h, UINT n, UINT, const float (*v)[6]) {
    Use u(h);
    auto& k = u.add<ViewportsCmd>(Op::Viewports);
    k.count = min_u(n, 16);
    memcpy(k.v, v, k.count * sizeof k.v[0]);
    u.c.push();
}
void set_scissors(Handle h, UINT n, UINT, const RECT* r) {
    Use u(h);
    auto& k = u.add<ScissorsCmd>(Op::Scissors);
    k.count = min_u(n, 16);
    memcpy(k.r, r, k.count * sizeof k.r[0]);
    u.c.push();
}
void set_targets(Handle h, const Handle* t, UINT n, UINT, Handle depth, const Handle* uav, const UINT* counts, UINT uav_start, UINT uav_count, UINT, UINT) {
    Use u(h);
    auto& k = u.add<TargetsCmd>(Op::Targets);
    memset(k.target, 0, sizeof k - sizeof(Command));
    unbind(u.d, DrawnTo, 0, 8), unbind(u.d, DrawUav, 0, 64);
    for (UINT i = 0; i < n && i < 8; ++i) {
        k.target[i] = id_of(t[i]);
        bind(u.d, DrawnTo, i, t[i]);
    }
    k.depth = id_of(depth);
    k.uav_start = uav_start, k.uav_count = min_u(uav_count, 64);
    for (UINT i = 0; i < k.uav_count; ++i) {
        k.uav[i] = id_of(uav[i]);
        k.counts[i] = counts ? counts[i] : ~0u;
        if (uav[i].p) static_cast<ViewObject*>(uav[i].p)->of->gpu_writes = true;
        bind(u.d, DrawUav, i, uav[i]);
    }
    u.c.push();
}
void set_uavs(Handle h, UINT start, UINT n, const Handle* uav, const UINT* counts) {
    Use u(h);
    auto& k = u.add<UavsCmd>(Op::ComputeUavs);
    for (UINT i = 0; i < 64; ++i) k.counts[i] = ~0u;
    unbind(u.d, ComputeUav, start, n);
    for (UINT i = 0; i < n && start + i < 64; ++i) {
        u.d.cs_uav[start + i] = id_of(uav[i]);
        k.counts[start + i] = counts ? counts[i] : ~0u;
        if (uav[i].p) static_cast<ViewObject*>(uav[i].p)->of->gpu_writes = true;
        bind(u.d, ComputeUav, start + i, uav[i]);
    }
    k.start = 0, k.count = 64;
    memcpy(k.uav, u.d.cs_uav, sizeof k.uav);
    u.c.push();
}
void set_streams(Handle h, UINT n, UINT, const Handle* o, const UINT* offsets) {
    Use u(h);
    auto& k = u.add<StreamTargetsCmd>(Op::StreamTargets);
    for (UINT i = 0; i < 4; ++i) {
        auto* r = i < n ? static_cast<Resource*>(o[i].p) : nullptr;
        k.buffer[i] = r ? r->id : 0;
        k.offset[i] = r && offsets ? offsets[i] : ~0u;
        if (r) r->gpu_writes = true;
        u.d.streams[i] = r;
        if (r && !r->written) {  // how far stream output has come in this buffer
            r->written = u.c.take(256, Upload);
            if (r->written) memset(u.c.at(r->written), 0, 4);
        }
        k.counter[i] = r ? r->written.place() : Place{};
    }
    u.c.push();
}

// ---- drawing ----

void draw_command(Handle h, Op op, u32 count, u32 instances, u32 start, int base, u32 first) {
    Use u(h);
    if (u.d.skip) return;
    use_bound(u, false);
    auto& k = u.add<DrawCmd>(op);
    k.count = count, k.instances = instances, k.start = start, k.base = base, k.first_instance = first;
    u.c.push();
}
void draw(Handle h, UINT n, UINT start) { draw_command(h, Op::Draw, n, 1, start, 0, 0); }
void draw_indexed(Handle h, UINT n, UINT start, INT base) { draw_command(h, Op::DrawIndexed, n, 1, start, base, 0); }
void draw_instanced(Handle h, UINT n, UINT instances, UINT start, UINT first) { draw_command(h, Op::Draw, n, instances, start, 0, first); }
void draw_indexed_instanced(Handle h, UINT n, UINT instances, UINT start, INT base, UINT first) { draw_command(h, Op::DrawIndexed, n, instances, start, base, first); }
void indirect(Handle h, Op op, Handle b, UINT offset, bool indexed) {
    Use u(h);
    if (u.d.skip) return;
    use_bound(u, op == Op::DispatchIndirect);
    auto& k = u.add<IndirectCmd>(op);
    k.buffer = id_of(b), k.offset = offset, k.indexed = indexed;
    u.c.push();
}
void draw_indexed_indirect(Handle h, Handle b, UINT offset) { indirect(h, Op::DrawIndirect, b, offset, true); }
void draw_indirect(Handle h, Handle b, UINT offset) { indirect(h, Op::DrawIndirect, b, offset, false); }
void dispatch(Handle h, UINT x, UINT y, UINT z) {
    Use u(h);
    if (u.d.skip) return;
    use_bound(u, true);
    auto& k = u.add<DispatchCmd>(Op::Dispatch);
    k.x = x, k.y = y, k.z = z;
    u.c.push();
}
void dispatch_indirect(Handle h, Handle b, UINT offset) { indirect(h, Op::DispatchIndirect, b, offset, false); }
void draw_auto(Handle h) {  // as many vertices as stream output has written
    Use u(h);
    if (u.d.skip || !u.d.vertices || !u.d.vertices->written) return;
    use_bound(u, false);
    auto& k = u.add<CopyCountCmd>(Op::DrawAuto);
    k.counter = u.d.vertices->written.place(), k.offset = u.d.vertex_stride, k.to = u.d.vertex_offset;
    u.c.push();
}

void clear_target(Handle h, Handle v, const float* f) {
    Use u(h);
    draws_to(u, v, true);
    auto& k = u.add<ClearCmd>(Op::ClearTarget);
    k.view = id_of(v), k.flags = 0;
    memcpy(k.f, f, 16);
    u.c.push();
}
void clear_depth(Handle h, Handle v, UINT flags, float depth, u8 stencil) {
    Use u(h);
    auto& k = u.add<ClearCmd>(Op::ClearDepth);
    k.view = id_of(v), k.flags = flags & 3;
    k.f[0] = depth;
    k.u[1] = stencil;
    u.c.push();
}
template <int Numbers>
void clear_uav(Handle h, Handle v, const UINT* x) {
    Use u(h);
    draws_to(u, v, true);
    auto& k = u.add<ClearCmd>(Op::ClearUav);
    k.view = id_of(v), k.flags = Numbers;
    memcpy(k.u, x, 16);
    u.c.push();
}
// Direct3D 11.1: rectangles of a view of any kind; none is all of it.
void clear_view(Handle h, UINT, Handle view, const float* color, const RECT* rects, UINT n) {
    if (!view.p) return;
    if (!rects) n = 0;
    Use u(h);
    auto& v = *static_cast<ViewObject*>(view.p);
    if (v.kind != ViewKind::Depth) draws_to(u, view, !n);
    auto& k = u.add<ClearRectsCmd>(Op::ClearRects, n * sizeof(Area));
    k.view = v.id, k.count = n;
    k.flags = v.kind == ViewKind::Depth ? 1 : 0;
    memcpy(k.f, color, 16);
    if (n) memcpy(static_cast<void*>(&k + 1), rects, n * sizeof(Area));
    u.c.push();
}
void discard(Handle, UINT, Handle, const RECT*, UINT) {}  // only says that the contents are not needed any more
void debug_binary(Handle, Handle, UINT, const void*) {}
void direct_flip(Handle, Handle, Handle, UINT, BOOL* can) { *can = FALSE; }
void generate_mips(Handle h, Handle v) {
    Use u(h);
    u.object(Op::GenerateMips, id_of(v));  // a shared texture has only one level
}
void copy_count(Handle h, Handle to, UINT offset, Handle view) {
    Use u(h);
    auto& v = *static_cast<ViewObject*>(view.p);
    auto& r = *static_cast<Resource*>(to.p);
    auto& k = u.add<CopyCountCmd>(Op::CopyCount);
    k.to = r.id, k.offset = offset, k.counter = v.counter.place();
    u.c.push();
    r.gpu_writes = true;
    r.busy = u.c.serial();
}
void flush(Handle h) {
    Use u(h);
    publish_drawn(u);
    u.c.flush();
}
BOOL flush_flags(Handle h, UINT) { return flush(h), TRUE; }

// ---- queries ----

enum { QEvent, QOcclusion, QTimestamp, QDisjoint, QStatistics, QOcclusionAny, QStreamStatistics, QStreamOverflow, QStatistics11 };
struct QueryArgs { UINT kind, misc; };
SIZE_T size_query(Handle, const void*) { return sizeof(Query); }
bool counts_stream(const Query& q) { return q.kind == QStreamStatistics || q.kind == QStreamOverflow || q.kind == 9 || q.kind == 13; }  // of stream 0
void create_query(Handle h, const QueryArgs* a, Handle to, Handle) {
    Use u(h);
    auto& q = *static_cast<Query*>(to.p);
    memset(static_cast<void*>(&q), 0, sizeof q);
    q.kind = a->kind;
    if (counts_stream(q) && u.c.refuses(gpu::LacksStreamOut, false)) return void(u.d.removed());
    q.id = u.c.new_id(Queries);
}
bool measured(const Query& q) { return counts_stream(q) || q.kind == QOcclusion || q.kind == QOcclusionAny || q.kind == QTimestamp; }
QueryType type_of(const Query& q) { return counts_stream(q) ? QueryType::StreamOut : q.kind == QTimestamp ? QueryType::Timestamp : q.kind == QOcclusionAny ? QueryType::OcclusionAny : QueryType::Occlusion; }
void query_command(Use& u, Op op, const Query& q) {
    auto& k = u.add<QueryCmd>(op);
    k.id = q.id, k.type = u32(type_of(q)), k.result = q.result.place();
    u.c.push();
}
void destroy_query(Handle h, Handle o) {
    Use u(h);
    auto& q = *static_cast<Query*>(o.p);
    u.c.give(q.result);
    u.c.free_id(Queries, q.id);
}
void begin_query(Handle h, Handle o) {
    Use u(h);
    auto& q = *static_cast<Query*>(o.p);
    q.began = true;
    if (measured(q)) query_command(u, Op::BeginQuery, q);
}
void end_query(Handle h, Handle o) {
    Use u(h);
    auto& q = *static_cast<Query*>(o.p);
    q.ended = true;
    if (measured(q)) {
        u.c.give(q.result);  // an earlier result may still be on its way there
        q.result = u.c.take(256, Upload);
        if (q.result) query_command(u, Op::EndQuery, q);
    }
    q.serial = u.c.serial();
}
bool query_result(Use& u, Query& q, void* data, UINT size, bool may_flush, bool wait) {
    if (q.ended && q.kind != QDisjoint) {
        if (wait) {
            u.c.wait(q.serial);
        } else {
            if (q.serial == u.c.serial() && may_flush) u.c.flush();
            if (q.serial == u.c.serial() || !u.c.poll(q.serial)) return false;
        }
    }
    u64 v[11] = {};
    if (measured(q) && q.result)
        for (int i = 0; i < 2; ++i) v[i] = reinterpret_cast<QueryResult*>(u.c.at(q.result))->value[i];  // written and needed, of a stream
    u32 n = 8;
    switch (q.kind) {
    case QEvent: v[0] = 1, n = 4; break;
    case QOcclusionAny: n = 4; break;
    case QDisjoint: v[0] = u.c.header().timestamp_frequency, n = 16; break;
    case QStatistics: n = 64; break;
    case QStatistics11: n = 88; break;
    case QStreamOverflow: case 13: v[0] = v[1] > v[0], n = 4; break;
    case 14: case 15: case 16: n = 4; break;
    case QStreamStatistics: case 9: case 10: case 11: case 12: n = 16; break;
    }
    if (data) memcpy(data, v, min_u(n, size));
    return true;
}
void query_data(Handle h, Handle o, void* data, UINT size, UINT flags) {
    bool ready, lost;
    {
        Use u(h);
        if (!(flags & 1)) publish_drawn(u);  // this is a flush too
        ready = query_result(u, *static_cast<Query*>(o.p), data, size, !(flags & 1), false);
        lost = u.c.lost();
    }
    if (!ready) lost ? void(dev(h).removed()) : dev(h).error(kStillDrawing);
}
void set_predicate(Handle h, Handle o, BOOL value) {
    Use u(h);
    u.d.skip = false;
    if (!o.p) return;
    u64 v[2] = {};
    query_result(u, *static_cast<Query*>(o.p), v, sizeof v, true, true);
    u.d.skip = (u32(v[0]) != 0) == (value != 0);
}

// ---- what there is ----

void format_support(Handle h, UINT f, UINT* caps) {
    const auto& formats = dev(h).client->header().formats;
    u32 x = f == kNV12 ? formats[kLuma] & formats[kColour] & ~u32(Vertex) : f < sizeof formats ? formats[f] : 0, r = 0;
    u32 ms = dev(h).client->header().max_samples;
    if (x & Sampled) r |= 1 | (x & Filtered ? 0x4000 : 0);
    if (x & (Target | Depth)) r |= (x & Target ? 2 : 0) | (ms ? 8 | 0x10 : 0);
    if (f == kNV12) r &= ~0x18u;
    if (f == 21 || f == 22 || f == 46 || f == 47) r &= ~8u;  // half of a depth buffer: only to read
    if (x & Blendable) r |= 4;
    if (x & Vertex) r |= 0x100;
    if (x & Storage) r |= 0x200;
    if (x & (Vertex | Sampled)) r |= 0x400;
    *caps = r ? r : 0x80000000;
}
void sample_quality(Handle h, UINT f, UINT count, UINT* levels) {
    UINT caps;
    format_support(h, f, &caps);
    bool ok = count == 1 || (count <= 8 && (dev(h).client->header().max_samples & count) && !(count & (count - 1)) && (caps & 8) && !(caps >> 31));
    *levels = ok;

}
void counter_info(Handle, UINT* info) { info[0] = info[1] = 0, *reinterpret_cast<u8*>(info + 2) = 0; }
void check_counter(Handle h, ...) { dev(h).error(HRESULT(0x887B0002)); }
void deferred_sizes(Handle, UINT* n, void*) { *n = 0; }
void relocate(Handle, void*) {}
void destroy_device(Handle h) {
    Device& d = dev(h);
    {
        Use u(d);
        auto& k = u.add<ContextCmd>(Op::Context);
        k.id = d.context, k.end = 1;
        u.c.push();
        u.c.give(d.frame);
        u.c.context = 0;
        u.c.free_id(Contexts, d.context);
        u.c.flush();
    }
    if (d.present) reinterpret_cast<HRESULT (*)(HANDLE, const HANDLE*)>(d.kernel[15])(d.runtime.p, &d.present);
    delete d.bound;
    Client::close(d.client);
}
void nothing(Handle) {}

template <int N>
SIZE_T missing(Handle) {
    say("[pntd3d] device function %d is not implemented", N);
    return 64;
}
template <int N>
struct Fill {
    static void at(void** t) {
        t[N] = reinterpret_cast<void*>(missing<N>);
        if constexpr (N > 0) Fill<N - 1>::at(t);
    }
};

// ---- presenting ----

struct PresentArgs {  // DXGI_DDI_ARG_PRESENT
    Handle device, from;
    UINT from_sub;
    Handle to;
    UINT to_sub;
    void* context;
    UINT flags, interval;
};
struct PresentCallbackArgs {  // DXGIDDICB_PRESENT
    UINT from, to;
    void* dxgi;
    HANDLE context;
    UINT count;
    HANDLE more[64];
    UINT *more_from, *more_to;
    UINT size;
    void* data;
    BOOLEAN composition;
    BOOL override_interval;
    UINT interval;
};

HRESULT present(PresentArgs* a) {
    Device& d = dev(a->device);
    auto& r = *static_cast<Resource*>(a->from.p);
    if (!r.surface)
        if (HRESULT e = make_surface(d, r, nullptr); e < 0) return e;
    {
        Use u(d);
        if (auto* s = r.surface->image) {
            s->shown = true;
            if (s->drawn && !publish(u, &s, 1)) return u.c.lost() ? d.removed() : E_OUTOFMEMORY;
        } else {
            if (!r.surface->memory) return E_OUTOFMEMORY;
            if (!r.surface->newer) {
                auto& k = u.add<PresentCmd>(Op::Present);
                k.image = r.id, k.layer = a->from_sub / r.mips, k.to = r.surface->memory.place(), k.pitch = r.surface->pitch, k.width = r.width, k.height = r.height;
                u.c.push();
                if (!u.c.wait(u.c.serial()) || u.c.lost()) return d.removed();
                d.shown = r.id;
            }  // else an earlier frame once more: it is there
        }
    }
    PresentCallbackArgs p;
    memset(&p, 0, sizeof p);
    p.from = r.surface->allocation;
    if (a->to.p) {
        auto* t = static_cast<Resource*>(a->to.p);
        p.to = t->surface ? t->surface->allocation : 0;
    }
    p.dxgi = a->context;
    p.context = d.present;
    return reinterpret_cast<HRESULT (*)(HANDLE, PresentCallbackArgs*)>(d.dxgi[0])(d.runtime.p, &p);
}
// The buffers of a swap chain after a present: the first one, which the program draws to, gets the place of the second one, and so
// on. The picture itself stays with it, only where it is copied to changes: it is the last frame then, and not one from before,
// which does no harm to a program that draws anew what has changed since. The others are to be read only: a program copies from
// them what has not changed, or presents the last frame once more. For them counts what is in the memory of the place that they have
// now, which all came there with a present, and their images get it when they are used. The window manager's own chain is
// one too, and it does both: with a buffer that was never drawn to, all of the screen is black.
struct RotateArgs { Handle device; const Handle* resources; UINT count; };
HRESULT rotate(RotateArgs* a) {
    auto resource = [&](UINT i) { return static_cast<Resource*>(a->resources[i].p); };
    auto surface = [&](UINT i) { return resource(i)->surface; };
    UINT shared = 0;
    for (UINT i = 0; i < a->count; ++i) shared += surface(i) && surface(i)->image;
    if (shared && shared != a->count) return S_OK;
    Use u(a->device);
    if (!shared) {  // nobody else sees these buffers, only the kernel shows them; the one that was drawn to can be any of them
        for (UINT i = 0; i + 1 < a->count; ++i) std::swap(resource(i)->surface, resource(i + 1)->surface);
        for (UINT i = 0; i < a->count; ++i)
            if (surface(i)) surface(i)->newer = resource(i)->id != u.d.shown;
        return S_OK;
    }
    for (UINT i = 0; i + 1 < a->count; ++i) {
        auto &x = *surface(i), &y = *surface(i + 1);  // `resource` stays: the runtime frees its own allocations by it
        std::swap(x.image->id, y.image->id);
        std::swap(x.allocation, y.allocation), std::swap(x.shared, y.shared), std::swap(x.image, y.image);
    }
    for (UINT i = 0; i < a->count; ++i) {
        auto& s = *surface(i)->image;
        s.drawn = i == 0;
        s.changes = __atomic_load_n(&s.state().changes, __ATOMIC_ACQUIRE) - 1;
    }
    return S_OK;
}
struct GammaCaps { BOOL scale; float max, min; UINT points; float at[1025]; };
struct GammaArgs { Handle device; GammaCaps* caps; };
HRESULT gamma_caps(GammaArgs* a) {
    a->caps->scale = FALSE, a->caps->max = 1, a->caps->min = 0, a->caps->points = 17;
    for (int i = 0; i < 17; ++i) a->caps->at[i] = float(i) / 16;
    return S_OK;
}
HRESULT fine(void*) { return S_OK; }
struct ResidencyArgs { Handle device; const Handle* resources; UINT* status; SIZE_T count; };
HRESULT residency(ResidencyArgs* a) {
    for (SIZE_T i = 0; i < a->count; ++i) a->status[i] = 1;  // fully resident
    return S_OK;
}
struct ResolveSharedArgs { Handle device, resource; };
HRESULT resolve_shared(ResolveSharedArgs* a) {
    Use u(a->device);
    auto* s = a->resource.p ? shared_image(*static_cast<Resource*>(a->resource.p)) : nullptr;
    if (s && s->drawn && for_others(*s) && !publish(u, &s, 1) && u.c.lost()) return u.d.removed();
    return S_OK;
}
struct BltArgs { Handle device, to; UINT to_sub, left, top, right, bottom; Handle from; UINT from_sub, flags, rotate; };
HRESULT blt(BltArgs* a) {
    Use u(a->device);
    auto &t = *static_cast<Resource*>(a->to.p), &f = *static_cast<Resource*>(a->from.p);
    if (f.samples > 1 && t.samples == 1) {
        draws_to(u, t);
        auto& k = u.add<CopyImageCmd>(Op::Resolve);
        memset(static_cast<void*>(&k.to), 0, sizeof k - sizeof(Command));
        k.to = t.id, k.to_mip = a->to_sub % t.mips, k.to_layer = a->to_sub / t.mips, k.from = f.id, k.from_layer = a->from_sub / f.mips;
        u.c.push();
    } else {
        copy_part(u, t, a->to_sub, a->left, a->top, 0, f, a->from_sub, nullptr);
    }
    return S_OK;
}

struct Blt1Args { Handle device, to; UINT to_sub, left, top, right, bottom; Handle from; UINT from_sub; RECT part; UINT flags, rotate; };
HRESULT blt_part(Blt1Args* a) {
    Use u(a->device);
    const Box box{a->part.left, a->part.top, 0, a->part.right, a->part.bottom, 1};
    copy_part(u, *static_cast<Resource*>(a->to.p), a->to_sub, a->left, a->top, 0, *static_cast<Resource*>(a->from.p), a->from_sub, &box);
    return S_OK;
}
struct ReclaimArgs { Handle device; const Handle* resources; BOOL* discarded; UINT count; };
HRESULT reclaim(ReclaimArgs* a) {  // what was offered to others is all still there
    for (UINT i = 0; a->discarded && i < a->count; ++i) a->discarded[i] = FALSE;
    return S_OK;
}

// ---- the adapter ----

SIZE_T size_device(Handle, const UINT*) { return sizeof(Device); }

template <typename R, typename... A>
void* fn(R (*f)(A...)) { return reinterpret_cast<void*>(f); }

HRESULT create_device(Handle, CreateDeviceArgs* a) {
    Client* client = Client::open();
    if (!client) return E_FAIL;
    auto& d = *static_cast<Device*>(a->device.p);
    memset(static_cast<void*>(&d), 0, sizeof d);
    d.client = client;
    d.runtime = a->runtime;
    d.core = a->core;
    d.kernel = a->kernel;
    d.callbacks = a->core_callbacks;
    d.bound = new std::vector<Bound>;
    {
        Locked l(*client);
        d.context = client->new_id(Contexts);
    }
    struct {
        UINT node, engine, flags;
        void* data;
        UINT size;
        HANDLE context;
        void* commands; UINT commands_size; void* allocations; UINT allocations_size; void* patches; UINT patches_size;
        u64 address;
    } ctx = {};
    HRESULT e = reinterpret_cast<HRESULT (*)(HANDLE, void*)>(d.kernel[14])(d.runtime.p, &ctx);
    if (e < 0) return delete d.bound, Client::close(client), e;
    d.present = ctx.context;

    const bool newer = a->interface_version >= kDirect3D11_1;
    void** t = a->funcs;
    Fill<kFunctions - 1>::at(t);
    if (newer) Fill<kFunctions11_1 - 1>::at(t);
    t[DefaultConstantBufferUpdateSubresourceUP] = t[ResourceUpdateSubresourceUP] = fn(update);
#define STAGE(p, S)                                                       \
    t[p##SetConstantBuffers] = newer ? fn(set_constants<S>) : fn(set_slots<Op::Constants, S>); \
    t[p##SetShaderResources] = fn(set_slots<Op::Textures, S>);            \
    t[p##SetSamplers] = fn(set_slots<Op::Samplers, S>);                   \
    t[p##SetShader] = fn(set_shader<S>);                                  \
    t[p##SetShaderWithIfaces] = fn(set_shader_ifaces<S>);
    STAGE(Vs, VS) STAGE(Ps, PS) STAGE(Gs, GS) STAGE(Hs, HS) STAGE(Ds, DS) STAGE(Cs, CS)
#undef STAGE
    t[DrawIndexed] = fn(draw_indexed);
    t[Draw] = fn(draw);
    t[DrawIndexedInstanced] = fn(draw_indexed_instanced);
    t[DrawInstanced] = fn(draw_instanced);
    t[DrawIndexedInstancedIndirect] = fn(draw_indexed_indirect);
    t[DrawInstancedIndirect] = fn(draw_indirect);
    t[DrawAuto] = fn(draw_auto);
    t[Dispatch] = fn(dispatch);
    t[DispatchIndirect] = fn(dispatch_indirect);
    for (int i : {DynamicIABufferMapNoOverwrite, DynamicConstantBufferMapDiscard, DynamicIABufferMapDiscard, DynamicResourceMapDiscard, StagingResourceMap, ResourceMap})
        t[i] = fn(map);
    for (int i : {DynamicIABufferUnmap, DynamicConstantBufferUnmap, DynamicResourceUnmap, StagingResourceUnmap, ResourceUnmap}) t[i] = fn(unmap);
    t[ResourceIsStagingBusy] = fn(staging_busy);
    t[IaSetInputLayout] = fn(set_layout);
    t[IaSetVertexBuffers] = fn(set_vertex_buffers);
    t[IaSetIndexBuffer] = fn(set_index_buffer);
    t[IaSetTopology] = fn(set_topology);
    t[SetRenderTargets] = fn(set_targets);
    t[SetBlendState] = fn(set_blend);
    t[SetDepthStencilState] = fn(set_depth);
    t[SetRasterizerState] = fn(set_raster);
    t[SetViewports] = fn(set_viewports);
    t[SetScissorRects] = fn(set_scissors);
    t[SoSetTargets] = fn(set_streams);
    t[CsSetUnorderedAccessViews] = fn(set_uavs);
    t[QueryBegin] = fn(begin_query);
    t[QueryEnd] = fn(end_query);
    t[QueryGetData] = fn(query_data);
    t[SetPredication] = fn(set_predicate);
    t[ResourceCopyRegion] = t[ResourceConvertRegion] = fn(copy_region);
    t[ResourceCopy] = t[ResourceConvert] = fn(copy);
    t[ResourceResolveSubresource] = fn(resolve);
    t[ClearRenderTargetView] = fn(clear_target);
    t[ClearDepthStencilView] = fn(clear_depth);
    t[ClearUnorderedAccessViewUint] = fn(clear_uav<1>);
    t[ClearUnorderedAccessViewFloat] = fn(clear_uav<0>);
    t[Flush] = newer ? fn(flush_flags) : fn(flush);
    t[GenMips] = fn(generate_mips);
    t[CopyStructureCount] = fn(copy_count);
    for (int i : {ShaderResourceViewReadAfterWriteHazard, ResourceReadAfterWriteHazard, SetTextFilterSize, SetResourceMinLOD})
        t[i] = fn(nothing);
    t[RelocateDeviceFuncs] = fn(relocate);
    t[CalcPrivateResourceSize] = fn(size_resource);
    t[CreateResource] = fn(create_resource);
    t[CalcPrivateOpenedResourceSize] = fn(size_opened);
    t[OpenResource] = fn(open_resource);
    t[DestroyResource] = fn(destroy_resource);
    t[CalcPrivateShaderResourceViewSize] = t[CalcPrivateRenderTargetViewSize] = t[CalcPrivateDepthStencilViewSize] = t[CalcPrivateUnorderedAccessViewSize] = fn(size_view);
    void (*views[])(Handle, const ViewArgs*, Handle, Handle) = {create_view<ViewKind::Texture>, create_view<ViewKind::Target>, create_view<ViewKind::Depth>, create_view<ViewKind::Uav>};
    t[CreateShaderResourceView] = fn(views[0]);
    t[CreateRenderTargetView] = fn(views[1]);
    t[CreateDepthStencilView] = fn(views[2]);
    t[CreateUnorderedAccessView] = fn(views[3]);
    t[DestroyShaderResourceView] = t[DestroyRenderTargetView] = t[DestroyDepthStencilView] = t[DestroyUnorderedAccessView] = fn(destroy_view);
    t[CalcPrivateElementLayoutSize] = t[CalcPrivateBlendStateSize] = t[CalcPrivateDepthStencilStateSize] = t[CalcPrivateRasterizerStateSize] = t[CalcPrivateSamplerSize] = fn(size_small);
    t[CreateElementLayout] = fn(create_layout);
    t[DestroyElementLayout] = fn(destroy_small<Layouts, Op::DestroyLayout>);
    t[CreateBlendState] = newer ? fn(create_blend<TargetBlendArgs1>) : fn(create_blend<TargetBlendArgs>);
    t[DestroyBlendState] = fn(destroy_small<Blends, Op::DestroyBlend>);
    t[CreateDepthStencilState] = fn(create_depth);
    t[DestroyDepthStencilState] = fn(destroy_small<Depths, Op::DestroyDepth>);
    t[CreateRasterizerState] = newer ? fn(create_raster<RasterArgs1>) : fn(create_raster<RasterArgs>);
    t[DestroyRasterizerState] = fn(destroy_small<Rasters, Op::DestroyRaster>);
    t[CreateSampler] = fn(create_sampler);
    t[DestroySampler] = fn(destroy_small<Samplers, Op::DestroySampler>);
    t[CalcPrivateShaderSize] = t[CalcPrivateTessellationShaderSize] = fn(size_shader);
    t[CreateVertexShader] = t[CreatePixelShader] = t[CreateGeometryShader] = t[CreateHullShader] = t[CreateDomainShader] = fn(create_shader);
    t[CreateComputeShader] = fn(create_compute_shader);
    t[CalcPrivateGeometryShaderWithStreamOutput] = fn(size_geometry);
    t[CreateGeometryShaderWithStreamOutput] = fn(create_geometry);
    t[DestroyShader] = fn(destroy_small<Shaders, Op::DestroyShader>);
    t[CalcPrivateQuerySize] = fn(size_query);
    t[CreateQuery] = fn(create_query);
    t[DestroyQuery] = fn(destroy_query);
    t[CheckFormatSupport] = fn(format_support);
    t[CheckMultisampleQualityLevels] = fn(sample_quality);
    t[CheckCounterInfo] = fn(counter_info);
    t[CheckCounter] = reinterpret_cast<void*>(check_counter);
    t[CheckDeferredContextHandleSizes] = fn(deferred_sizes);
    t[DestroyDevice] = fn(destroy_device);
    if (newer) {
        t[Discard] = fn(discard);
        t[AssignDebugBinary] = fn(debug_binary);
        t[DynamicConstantBufferMapNoOverwrite] = fn(map);
        t[CheckDirectFlipSupport] = fn(direct_flip);
        t[ClearView] = fn(clear_view);
        if (a->sub_object) *a->sub_object = nullptr;  // no decoder and no video processor: there is no ID3D11VideoDevice, as with WARP
    }

    d.dxgi = reinterpret_cast<void**>(a->dxgi.callbacks);
    void** g = a->dxgi.funcs;
    g[0] = fn(present);
    g[1] = fn(gamma_caps);
    g[2] = fn(fine);       // SetDisplayMode
    g[3] = fn(fine);       // SetResourcePriority
    g[4] = fn(residency);
    g[5] = fn(rotate);     // RotateResourceIdentities
    g[6] = fn(blt);
    g[7] = fn(resolve_shared);       // ResolveSharedResource
    if (newer) {                     // DXGI1_2_DDI_BASE_FUNCTIONS
        g[8] = fn(blt_part);         // Blt1
        g[9] = fn(fine);             // OfferResources
        g[10] = fn(reclaim);         // ReclaimResources
    }
    return S_OK;
}

HRESULT close_adapter(Handle h) { return Client::close(static_cast<Client*>(h.p)), S_OK; }
HRESULT versions(Handle, UINT32* n, UINT64* v) {
    constexpr UINT all = sizeof kVersions / sizeof *kVersions;
    if (v) memcpy(v, kVersions, min_u(*n, all) * sizeof *kVersions);
    *n = all;
    return S_OK;
}
HRESULT caps(Handle, const CapsArgs* a) {
    memset(a->data, 0, a->size);
    if (a->type == 130) *static_cast<UINT*>(a->data) = 0x7;  // 3DPIPELINESUPPORT: 10.0, 10.1, 11.0
    if (a->type == 129) *static_cast<UINT*>(a->data) = 0x2;  // SHADER: compute shaders
    return S_OK;
}

}  // namespace

extern "C" __declspec(dllexport) HRESULT OpenAdapter10_2(OpenAdapterArgs* a) {
    Client* c = Client::open();
    if (!c) return E_FAIL;
    *a->funcs = {size_device, create_device, close_adapter, versions, caps};
    a->adapter.p = c;
    return S_OK;
}
