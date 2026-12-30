// Direct3D 10 and 11 shader bytecode (shader models 4 and 5) to SPIR-V.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace dxbc {

using u8 = uint8_t;
using u32 = uint32_t;

enum class Stage : u8 { Pixel = 0, Vertex = 1, Geometry = 2, Hull = 3, Domain = 4, Compute = 5 };
enum class Kind : u8 { Constants, Sampler, Texture, TypedBuffer, RawBuffer, Image, ImageBuffer, RwBuffer, Counter };
// As the bytecode numbers them (D3D10_SB_RESOURCE_DIMENSION).
enum Dim : u8 { Unknown, Buffer, Tex1D, Tex2D, Tex2DMS, Tex3D, Cube, Tex1DArray, Tex2DArray, Tex2DMSArray, CubeArray };

// Where a slot is in its stage's descriptor set.
constexpr u32 kConstants = 0, kSamplers = 16, kResources = 32, kUavs = 160, kCounters = 224;

struct Slot {
    Kind kind;
    Dim dim;
    u8 slot;     // the Direct3D slot
    u32 binding;  // the Vulkan binding
    u8 type;      // of a texture: what the shader reads: 0 float, 1 signed, 2 unsigned
};

struct StreamOut {
    u8 stream, reg, first, count, slot;  // reg 0xFF: a gap
    u32 offset;
};

// What a translation depends on besides the bytecode.
struct Key {
    u8 in[32] = {};             // vertex shader: the type of each input register: 0 float, 1 unsigned, 2 signed
    u8 out[8] = {};             // pixel shader: the same for each render target
    u8 alpha_red = 0;           // pixel shader: the render targets (bits) whose red takes the shader's alpha
    uint64_t alpha_uavs = 0;    // the typed UAVs (bits) of which the same is true
    u8 large[16] = {};          // the DXGI formats of the typed buffers in the first slots that have more elements than a texel buffer may have
    bool link_all = false;      // the next stage is not the rasterizer: it reads system values as plain registers
    bool dual_source = false;   // pixel shader: o1 is the second source of target 0's blending
    u8 patch = 0;               // hull shader: control points that come in
    u32 pass = 0;               // hull shader: the registers that come in, for one that only passes its control points on
    std::vector<StreamOut> so;
    u32 so_stride[4] = {};
    u32 so_id = 0;              // which declaration that is
    bool operator==(const Key& o) const {
        if (alpha_red != o.alpha_red || alpha_uavs != o.alpha_uavs || link_all != o.link_all || dual_source != o.dual_source || patch != o.patch || pass != o.pass || so_id != o.so_id) return false;
        for (int i = 0; i < 32; ++i) if (in[i] != o.in[i]) return false;
        for (int i = 0; i < 8; ++i) if (out[i] != o.out[i]) return false;
        for (int i = 0; i < 16; ++i) if (large[i] != o.large[i]) return false;
        return true;
    }
};

// Whether a shader can read a typed buffer of this format as plain words, by Key::large.
bool reads_words(u32 format);

struct Info {
    Stage stage = Stage::Pixel;
    std::vector<Slot> slots;
    u32 inputs = 0, outputs = 0;  // registers, one bit each
    u32 gs_input = 0;             // vertices of an input primitive
    u32 control_points = 0;       // hull shader: output control points
    bool writes_depth = false, has_discard = false, clips = false;
    u32 group[3] = {};
};

// The bytecode starts with the version token. On failure returns false and says why.
bool translate(const u32* code, u32 words, const Key& key, u32 set, std::vector<u32>& out, Info& info, std::string& error);

// Finds the bytecode in a DXBC container, for tests.
const u32* find_code(const void* container, size_t size, u32& words);

}  // namespace dxbc
