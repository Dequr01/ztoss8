// How the user-mode display driver (driver/umd, a Windows DLL) talks to the process that has
// the phone's Vulkan driver (driver/gpu), and to the kernel in between.
//
// Commands go through a ring in shared memory. Everything the processor writes for the GPU or
// reads from it (vertices, constants, textures on their way) is in arenas: Vulkan memory that is
// mapped in both processes. The driver hands out pieces of them itself, and takes a piece back
// once the GPU has finished the submission that used it last.
#pragma once
#include <stdint.h>

namespace gpu {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;

constexpr u32 kRingSize = 16u << 20;   // a power of two; the ring follows the header's page
constexpr u32 kHeader = 4096;
constexpr u32 kGpuAdapter = 0x40000080;  // the kernel's handle of the adapter
constexpr u32 kArenaTail = 65536;        // the end of an arena stays free: constants are bound 64 KB at a time

struct Header {
    volatile u32 head;       // bytes written, ever
    volatile u32 tail;       // bytes read, ever
    volatile u32 completed;  // the last submission the GPU has finished
    volatile u32 sleeping;   // the reader waits for a wake
    volatile u32 waiting;    // somebody waits for `completed`
    volatile u32 lost;       // the reader is gone, or could not start
    volatile u32 ready;
    u32 max_samples;         // bits: 2, 4, 8
    u64 timestamp_frequency;
    u8 formats[192];         // Features of each DXGI format
    // From the kernel, before the Vulkan process starts:
    u32 exempt;              // the program is known to do without what Lack names
    u32 fail_shader;         // for tests: the shader with this number counts as one that the GPU lacks something for
    // From the Vulkan process:
    u32 lacks;               // Lack bits
    char name[96];           // the GPU's
    char why[160];           // it ends
    // Appended at the end so pntd3d.dll's field offsets remain unchanged:
    u32 skip_self_test;      // kernel -> pntgpu: an earlier pntgpu in this session already passed draws_and_shares()
    u32 use_copy;            // bidirectional: 1 if VK_KHR_external_memory_fd was not usable
};
// Direct3D 11.0 has these and some phones' GPUs do not. A program that is exempt gets the driver all the same; when it
// makes a shader (or a query) that needs one of them, that fails, and WARP takes over for the rest of the session.
enum Lack : u32 { LacksGeometry = 1, LacksStreamOut = 2, LacksClips = 4, FailsForTest = 8 };
enum Features : u8 { Sampled = 1, Target = 2, Blendable = 4, Depth = 8, Vertex = 16, Storage = 32, Decoded = 64, Filtered = 128 };

// D3DKMTEscape on the GPU adapter: driver-private data for the kernel.
struct Escape {
    static constexpr u32 kMagic = 0x47544E50;  // "PNTG"
    enum : u32 { Connect = 1, AddArena, Wake, Wait, Disconnect, Unfit, Copy };
    u32 magic, op;
    u32 a, b;   // AddArena: kind, and out its number. Wait: the submission, milliseconds. Unfit: Lack bits. Copy: byte count
    u64 p;      // Connect: out the ring's address. AddArena: size, and out its address. Copy: pointer to CopyArgs
    u32 link, pad;  // out of Connect: which Vulkan process, for all the others
};

struct CopyArgs {
    u64 dst;
    u64 src;
};

// A texture that processes share is memory of the kernel's (win32k/dxgk_share.cpp), into which each process copies what
// it has drawn. This stands behind the pixels, so that a process with an image of its own on the GPU sees that the memory has
// become newer than the image. `changes` goes on after each change: by the driver when it has copied a picture there, and by
// the kernel when WARP has done commands that draw into the texture. While it has such commands, `drawing` is not 0: the memory may
// change at any moment then, and the kernel hears of their end a little later than the program itself.
struct SharedTail {
    volatile u32 changes, drawing;
    volatile u32 outside;  // from the kernel: another process has it, or can open it without a word, by its global handle
    u32 pad;
    u64 id;  // the same in all processes, wherever they see the memory; never 0
};
constexpr u32 kSharedTail = 64;  // the room for it
constexpr u64 shared_tail_at(u64 size) { return (size + 63) & ~u64(63); }  // size: of the pixels, as the texture was made

// The kernel to the Vulkan process, on their socket; the answer comes with the arena's descriptor.
struct ArenaRequest {
    u32 kind, pad;
    u64 size;
};
enum ArenaKind : u32 {
    Upload,    // write-combined: fast to write, slow to read
    Readback,  // cached
};

struct Place {  // memory in an arena
    u32 arena = 0, offset = 0;
};

enum class Op : u32 {
    Pad, Flush, Present, Context,
    CreateImage, DestroyImage, CreateBuffer, MoveBuffer, DestroyBuffer, CreateView, DestroyView, CreateShader, DestroyShader, CreateLayout,
    DestroyLayout, CreateBlend, DestroyBlend, CreateDepth, DestroyDepth, CreateRaster, DestroyRaster, CreateSampler, DestroySampler,
    ImageUpload, ImageReadback, CopyBuffer, CopyImage, Resolve, GenerateMips,
    VertexBuffers, IndexBuffer, Topology, Layout, Shader, Constants, Textures, Samplers, Targets, ComputeUavs, Viewports, Scissors, Blend,
    DepthState, Raster, StreamTargets,
    ClearTarget, ClearDepth, ClearUav, Draw, DrawIndexed, DrawIndirect, Dispatch, DispatchIndirect, DrawAuto, BeginQuery, EndQuery, Predicate,
    CreateQuery, DestroyQuery, CopyCount,
    ConstantRanges, ClearRects,
};

struct Command {
    Op op;
    u32 size;  // with this header, a multiple of 8
};

// Objects are numbered by the driver, each kind on its own; number 0 is none.
struct FlushCmd : Command { u32 serial, pad; };
struct ContextCmd : Command { u32 id, end; };
struct ObjectCmd : Command { u32 id, value; };
struct PresentCmd : Command { u32 image, layer; Place to; u32 pitch, width, height, pad; };
struct ImageCmd : Command {
    u32 id, format, dimension;  // 1 to 3
    u32 width, height, depth, mips, layers, samples, bind, misc, pad;
};
struct BufferCmd : Command { u32 id, size_bytes; Place at; u32 bind, stride; };
enum class ViewKind : u32 { Texture, Target, Depth, Uav };
struct ViewCmd : Command {
    u32 id, resource;
    ViewKind kind;
    u32 format, dimension;  // dxbc::Dim
    u32 first, count;       // elements of a buffer; first layer and layers of an image (or depth slices)
    u32 mip, mips, flags;   // Uav flags: 1 raw, 2 append, 4 counter; Depth flags: 1 and 2 read-only
    Place counter;
    u32 pad;
};
struct ShaderCmd : Command { u32 id, words, so_count, raster_stream; u32 so_stride[4]; /* code, then the stream output entries */ };
struct StreamEntry { u8 stream, reg, first, count, slot, pad[3]; u32 offset; };
struct LayoutElement { u32 slot, offset, format, per_instance, step, reg; };
struct LayoutCmd : Command { u32 id, count; /* elements */ };
struct BlendTarget { u32 enable, src, dst, op, src_alpha, dst_alpha, op_alpha, mask; };
struct BlendCmd : Command { u32 id, coverage; BlendTarget target[8]; };
struct StencilFace { u32 fail, depth_fail, pass, func; };
struct DepthCmd : Command { u32 id, enable, write, func, stencil, read_mask, write_mask, pad; StencilFace front, back; };
struct RasterCmd : Command { u32 id, fill, cull, ccw; int32_t bias; float clamp, slope; u32 depth_clip, scissor, multisample, line_aa, samples; };  // samples: without a target, or 0
struct SamplerCmd : Command { u32 id, filter, address[3]; float lod_bias; u32 anisotropy, func; float border[4], min_lod, max_lod; };
struct TransferCmd : Command {
    u32 image, mip, layer;
    u32 x, y, z, w, h, d;
    Place at;
    u32 row_pitch, slice_pitch, pad;
};
struct CopyBufferCmd : Command { u32 to, from; u32 to_offset, from_offset, bytes, pad; Place place; /* when from is 0 */ };
struct CopyImageCmd : Command { u32 to, to_mip, to_layer, x, y, z, from, from_mip, from_layer, fx, fy, fz, w, h, d, format; };
struct VertexBuffer { u32 buffer, stride, offset; };
struct VertexBuffersCmd : Command { u32 start, count; /* VertexBuffer, padded */ };
struct IndexBufferCmd : Command { u32 buffer, format, offset, pad; };
struct BindCmd : Command { u32 stage, start, count, pad; /* numbers, padded; for ConstantRanges then where each begins, in bytes */ };
struct TargetsCmd : Command { u32 target[8], depth, uav_start, uav_count, pad; u32 uav[64], counts[64]; };
struct UavsCmd : Command { u32 start, count; u32 uav[64], counts[64]; };
struct ViewportsCmd : Command { u32 count, pad; float v[16][6]; };
struct ScissorsCmd : Command { u32 count, pad; int32_t r[16][4]; };
struct BlendStateCmd : Command { u32 id, mask; float factor[4]; };
struct StreamTargetsCmd : Command { u32 buffer[4], offset[4]; Place counter[4]; };
struct ClearCmd : Command { u32 view, flags; union { float f[4]; u32 u[4]; }; };  // flags: Depth 1 and stencil 2; UAVs: 1 as numbers
struct Area { int32_t left, top, right, bottom; };
struct ClearRectsCmd : ClearCmd { u32 count, pad; /* Areas; of a buffer, elements from left to right */ };
struct DrawCmd : Command { u32 count, instances, start; int32_t base; u32 first_instance, pad; };
struct IndirectCmd : Command { u32 buffer, offset, indexed, pad; };
struct DispatchCmd : Command { u32 x, y, z, pad; };
struct QueryCmd : Command { u32 id, type; Place result; };  // CreateQuery and EndQuery say where the result goes
struct CopyCountCmd : Command { u32 to, offset; Place counter; };

enum class QueryType : u32 { Occlusion, OcclusionAny, Timestamp, Statistics, StreamOut };

// A query's result in its arena.
struct QueryResult {
    volatile u64 value[11];
};

}  // namespace gpu
