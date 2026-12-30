// The Direct3D driver for the phone's GPU (driver/umd, driver/gpu), and WARP beside it. First what is drawn into textures
// that have only alpha, which are red ones on a GPU without VK_KHR_maintenance5. Then two programs, a 64-bit and a 32-bit one
// (tests/arm32/gpu32.c, the same source), with textures that both have: each has to see what the other has drawn, whether its view
// stays bound or not, and whichever of the two draws with the GPU. All numbers are such that no rounding shows. In between what
// a camera's picture needs, and what the runtime promises programs of a driver for Direct3D 11.1.
//   gpu.exe PROGRAM    the test; PROGRAM is the other one
//   gpu.exe chain      only the buffers of a swap chain: it needs dwm.exe (test.sh chain)
// link: d3d11.dll D3DCompiler_47.dll kernelbase.dll ntdll.dll win32u.dll
#include "../src/test.h"

typedef __SIZE_TYPE__ word;
typedef struct { u32 size; u16 *reserved, *desktop, *title; u32 x[8]; u16 show, cb; void* r2; HANDLE in, out, err; } Startup;
typedef struct { HANDLE process, thread; u32 pid, tid; } ProcessInfo;
IMPORT int CreateProcessW(const u16*, u16*, void*, void*, int, u32, void*, const u16*, Startup*, ProcessInfo*);
IMPORT u16* GetCommandLineW(void);
IMPORT HANDLE CreateEventW(void*, int, int, const u16*);
IMPORT int SetEvent(HANDLE);
IMPORT u32 WaitForSingleObject(HANDLE, u32);
IMPORT int CloseHandle(HANDLE);
IMPORT HANDLE GetModuleHandleW(const u16*);
IMPORT void* VirtualAlloc(void*, word, u32, u32);
IMPORT u32 NtGdiDdDDIEscape(const void*);

typedef i32 HR;
IMPORT HR D3D11CreateDevice(void*, u32 type, HANDLE, u32 flags, const u32*, u32, u32 sdk, void** device, u32* level, void** context);
IMPORT HR D3DCompile(const void*, word, const char*, const void*, void*, const char* entry, const char* target, u32, u32, void** code, void** errors);
typedef struct { u32 w, h, mips, layers, format, samples, quality, usage, bind, cpu, misc; } TextureDesc;
typedef struct { u32 bytes, usage, bind, cpu, misc, stride; } BufferDesc;
typedef struct { u32 enable, src, dst, op, src_alpha, dst_alpha, op_alpha; u8 mask; } Blend;
typedef struct { u32 coverage, independent; Blend target[8]; } BlendDesc;
typedef struct { void* data; u32 row, slice; } Mapped;
typedef struct { float x, y, w, h, near, far; } Viewport;
typedef struct { i32 left, top, right, bottom; } Rect;
typedef struct { u32 left, top, front, right, bottom, back; } Box;
typedef struct { const void* data; u32 row, slice; } Data;
typedef struct { u32 format, dimension, v[4]; } ViewDesc;

// The number of a method is its place in the interface of d3d11.h and dxgi.h.
#define CALL(object, number) (*(void***)(object))[number]
#define HRESULT_OF(object, number, types, ...) ((HR(*)types)CALL(object, number))(object, ##__VA_ARGS__)
#define VOID_OF(object, number, types, ...) ((void(*)types)CALL(object, number))(object, ##__VA_ARGS__)
static const GUID kResource = {0x035F3AB4, 0x482E, 0x4E50, {0xB4, 0x1F, 0x8A, 0x7F, 0x8B, 0xD8, 0x96, 0x0B}};    // IDXGIResource
static const GUID kKeyedMutex = {0x9D8E1289, 0xD7B3, 0x465F, {0x81, 0x26, 0x25, 0x0E, 0x34, 0x9A, 0xF8, 0x5D}};  // IDXGIKeyedMutex
static const GUID kTexture = {0x6F15AAF2, 0xD208, 0x4E89, {0x9A, 0xB4, 0x48, 0x95, 0x35, 0xD3, 0x4F, 0x9C}};     // ID3D11Texture2D
static const GUID kContext1 = {0xBB2C6FAA, 0xB5FB, 0x4082, {0x8E, 0x6B, 0x38, 0x8B, 0x8C, 0xFA, 0x90, 0xE1}};     // ID3D11DeviceContext1
static const GUID kDxgiDevice = {0x54EC77FA, 0x1377, 0x44E6, {0x8C, 0x32, 0x88, 0xFD, 0x5F, 0x44, 0xC8, 0x4C}};   // IDXGIDevice
static const GUID kFactory2 = {0x50C83A1C, 0xE072, 0x4C48, {0x87, 0xB0, 0x36, 0x30, 0xFA, 0x36, 0xA6, 0xD0}};     // IDXGIFactory2
enum { NV12 = 103, R8 = 61, RG8 = 49, RGBA = 28, A8 = 65, BGRA = 87, SEEN = 8, TARGET = 0x20, UAV = 0x80, SHARED = 2, KEYED = 0x100 };

static void *d, *c, *constants, *vs, *flat, *copy, *compute, *none;
static const char kCode[] =
    "cbuffer K : register(b0) { float4 k; }; Texture2D t : register(t0); RWTexture2D<unorm float4> u : register(u0);\n"
    "float4 vs(uint i : SV_VertexID) : SV_Position { return float4(float2((i << 1) & 2, i & 2) * float2(2, -2) + float2(-1, 1), 0, 1); }\n"
    "float4 flat() : SV_Target { return k; }\n"
    "float4 copy(float4 p : SV_Position) : SV_Target { return t.Load(int3(p.xy, 0)); }\n"
    "Texture2D colour : register(t1);\n"
    "float4 video(float4 p : SV_Position) : SV_Target { return float4(t.Load(int3(p.xy, 0)).r, colour.Load(int3(p.xy / 2, 0)).rg, 1); }\n"
    "float4 sad(float4 p : SV_Position) : SV_Target { uint4 r = msad4(0x20406080, uint2(0x21426384, 0x20406080), uint4(1, 2, 3, 4)); return float4(r) / 255; }\n"
    "struct Two { float4 colour : SV_Target0, part : SV_Target1; };\n"
    "Two two(float4 p : SV_Position) { Two r = {k, float4(t.Load(int3(p.xy, 0)).rgb, 1)}; return r; }\n"
    "StructuredBuffer<float4> parts : register(t2); Buffer<float4> texels : register(t3); RWBuffer<float> sums : register(u1);\n"
    "float4 lists(float4 p : SV_Position) : SV_Target { return p.x < 4 ? parts[uint(p.x)] : texels[uint(p.x) - 4]; }\n"
    "Buffer<uint> bytes : register(t4); Buffer<float4> halves : register(t5); Buffer<float4> parts8 : register(t6); Buffer<int> shorts : register(t7);\n"
    "float4 distant(float4 p : SV_Position) : SV_Target {\n"
    "    switch (uint(p.x)) {\n"
    "    case 0: return float4(bytes[3], bytes[70001], bytes[99998], 255) / 255.;\n"
    "    case 1: return halves[80000];\n"
    "    case 2: return parts8[90001];\n"
    "    case 3: return float4(shorts[65537] == -2, shorts[65538] == 300, shorts[99999] == -32768, 1);\n"
    "    case 4: return float4(bytes[100000], bytes[uint(p.x) - 5], shorts[1 << 30], 255) / 255.;\n"
    "    default: uint n; bytes.GetDimensions(n); return float4(n >= 100000 && n < 100004, 0, 0, 1); } }\n"
    "[numthreads(4, 1, 1)] void add(uint3 i : SV_DispatchThreadID) { sums[i.x] = sums[i.x] + parts[1][i.x]; }\n"
    "[numthreads(8, 8, 1)] void compute(uint2 i : SV_DispatchThreadID) { u[i] = k; }\n";

static void check(const char* what, HR e) {
    if (e >= 0) return;
    say("%s: %x\n", what, e);
    ExitProcess(1);
}
static void* shader(const char* entry, const char* target, int create) {
    void *code = 0, *errors = 0, *s = 0;
    check(entry, D3DCompile(kCode, sizeof kCode - 1, 0, 0, 0, entry, target, 0, 0, &code, &errors));
    const void* at = ((void* (*)(void*))CALL(code, 3))(code);
    word size = ((word(*)(void*))CALL(code, 4))(code);
    check(entry, HRESULT_OF(d, create, (void*, const void*, word, void*, void**), at, size, 0, &s));
    return s;
}
static const char* start_device(void) {
    u32 level;
    check("no device", D3D11CreateDevice(0, 1, 0, 0x820, 0, 0, 7, &d, &level, &c));  // BGRA, and for video, as Media Foundation's
    if (level < 0xB000) say("the device has only level %x\n", level);
    vs = shader("vs", "vs_4_0", 12), flat = shader("flat", "ps_4_0", 15), copy = shader("copy", "ps_4_0", 15), compute = shader("compute", "cs_5_0", 18);
    BufferDesc b = {16, 0, 4};
    check("no buffer", HRESULT_OF(d, 3, (void*, const BufferDesc*, const void*, void**), &b, 0, &constants));
    VOID_OF(c, 11, (void*, void*, void*, u32), vs, 0, 0);
    VOID_OF(c, 16, (void*, u32, u32, void**), 0, 1, &constants);
    VOID_OF(c, 71, (void*, u32, u32, void**), 0, 1, &constants);
    VOID_OF(c, 24, (void*, u32), 4);
    return GetModuleHandleW(L"d3d10warp.dll") ? "WARP" : "the GPU";
}
static void* texture(u32 format, u32 bind, u32 misc) {
    TextureDesc t = {8, 8, 1, 1, format, 1, 0, 0, bind, 0, misc};
    void* p = 0;
    check("no texture", HRESULT_OF(d, 5, (void*, const TextureDesc*, const void*, void**), &t, 0, &p));
    return p;
}
static void* view(int create, void* of) {  // 7: to read, 8: a UAV, 9: a render target
    void* v = 0;
    check("no view", HRESULT_OF(d, create, (void*, void*, const void*, void**), of, 0, &v));
    return v;
}
static u32 pixel(void* t, u32 format) {
    TextureDesc s = {8, 8, 1, 1, format, 1, 0, 3, 0, 0x20000, 0};
    void* p = 0;
    Mapped m = {0};
    check("no staging texture", HRESULT_OF(d, 5, (void*, const TextureDesc*, const void*, void**), &s, 0, &p));
    VOID_OF(c, 47, (void*, void*, void*), p, t);
    check("not mapped", HRESULT_OF(c, 14, (void*, void*, u32, u32, u32, Mapped*), p, 0, 1, 0, &m));
    const u8* at = (const u8*)m.data + 3 * m.row + 3 * (format == A8 ? 1 : 4);
    u32 v = format == A8 ? *at : *(const u32*)at;
    VOID_OF(c, 15, (void*, void*, u32), p, 0);
    HRESULT_OF(p, 2, (void*));
    return v;
}
static void set_color(float r, float g, float b, float a) {
    float k[4] = {r, g, b, a};
    VOID_OF(c, 48, (void*, void*, u32, const void*, const void*, u32, u32), constants, 0, 0, k, 0, 0);
}
static void draw(void* target, void* with) {
    Viewport p = {0, 0, 8, 8, 0, 1};
    VOID_OF(c, 44, (void*, u32, const Viewport*), 1, &p);
    VOID_OF(c, 33, (void*, u32, void**, void*), 1, &target, 0);
    VOID_OF(c, 9, (void*, void*, void*, u32), with, 0, 0);
    VOID_OF(c, 13, (void*, u32, u32), 3, 0);
}
static void clear(void* target, float r, float g, float b, float a) {
    float k[4] = {r, g, b, a};
    VOID_OF(c, 50, (void*, void*, const float*), target, k);
}

// ---- only alpha ----

static void *alpha, *alpha_seen, *target, *shown;
static void alpha_is(const char* what) {
    VOID_OF(c, 35, (void*, void*, const float*, u32), 0, 0, ~0u);
    VOID_OF(c, 33, (void*, u32, void**, void*), 1, &target, 0);
    VOID_OF(c, 8, (void*, u32, u32, void**), 0, 1, &alpha_seen);
    draw(target, copy);
    VOID_OF(c, 8, (void*, u32, u32, void**), 0, 1, &none);
    say("  %s: %x, a shader reads %x\n", what, pixel(alpha, A8), pixel(shown, RGBA));
}
static void blended(const char* what, Blend b, float a) {
    BlendDesc desc = {0, 0, {b}};
    void* state = 0;
    static const float constant[4] = {1, 1, 1, .4f};
    check("no blend state", HRESULT_OF(d, 20, (void*, const BlendDesc*, void**), &desc, &state));
    void* to = view(9, alpha);
    clear(to, 1, 1, 1, .2f);
    VOID_OF(c, 35, (void*, void*, const float*, u32), state, constant, ~0u);
    set_color(1, 0, 1, a);
    draw(to, flat);
    alpha_is(what);
}
static void only_alpha(void) {
    shown = texture(RGBA, TARGET, 0), target = view(9, shown);
    alpha = texture(A8, SEEN | TARGET | UAV, 0), alpha_seen = view(7, alpha);
    void *to = view(9, alpha), *any = view(8, alpha);
    clear(to, .2f, .4f, .6f, .8f), alpha_is("cleared, cc");
    set_color(.2f, .4f, .6f, .4f), draw(to, flat), alpha_is("drawn, 66");
    blended("added to .2, 99", (Blend){1, 1, 1, 1, 2, 2, 1, 15}, .4f);
    blended("over .2, ff", (Blend){1, 2, 6, 1, 2, 6, 1, 15}, 1);
    blended("times the target's .2, 33", (Blend){1, 1, 1, 1, 7, 1, 1, 15}, 1);
    blended("times the constant's .4, 66", (Blend){1, 1, 1, 1, 14, 1, 1, 15}, 1);
    blended("only alpha written, 99", (Blend){0, 2, 1, 1, 2, 1, 1, 8}, .6f);
    blended("all but alpha written, 33", (Blend){0, 2, 1, 1, 2, 1, 1, 7}, .6f);
    VOID_OF(c, 33, (void*, u32, void**, void*), 0, 0, 0);
    static const float k[4] = {.2f, .4f, .6f, .8f};
    VOID_OF(c, 52, (void*, void*, const float*), any, k), alpha_is("a view for any order cleared, cc");
    set_color(.2f, .4f, .6f, .4f);
    VOID_OF(c, 33, (void*, u32, void**, void*), 0, 0, 0);
    VOID_OF(c, 69, (void*, void*, void*, u32), compute, 0, 0);
    VOID_OF(c, 68, (void*, u32, u32, void**, const u32*), 0, 1, &any, 0);
    VOID_OF(c, 41, (void*, u32, u32, u32), 1, 1, 1);
    VOID_OF(c, 68, (void*, u32, u32, void**, const u32*), 0, 1, &none, 0);
    alpha_is("written by a compute shader, 66");
}

// ---- buffers that shaders read, and write ----

static u32 texel(void* t, u32 format, u32 x, u32 y);

static void* buffer(u32 bytes, u32 usage, u32 bind, u32 cpu, u32 misc, u32 stride, const void* with) {
    BufferDesc b = {bytes, usage, bind, cpu, misc, stride};
    Data data = {with, 0, 0};
    void* p = 0;
    check("no buffer", HRESULT_OF(d, 3, (void*, const BufferDesc*, const void*, void**), &b, with ? &data : 0, &p));
    return p;
}
static void* list_view(int create, void* of, u32 format, u32 count) {
    ViewDesc v = {format, 1, {0, count}};  // D3D11_SRV_DIMENSION_BUFFER and D3D11_UAV_DIMENSION_BUFFER
    void* o = 0;
    check("no view of a buffer", HRESULT_OF(d, create, (void*, void*, const void*, void**), of, &v, &o));
    return o;
}
static void lists(void) {
    enum { FLOAT = 41, FLOAT4 = 2, DYNAMIC = 2, STRUCTURED = 0x40 };
    float k[16] = {.2f, .4f, .6f, 1, .4f, .2f, .8f, 1, .6f, .6f, .2f, 1, 1, 0, 0, 1};
    void *parts = buffer(sizeof k, 0, SEEN, 0, STRUCTURED, 16, k), *texels = buffer(sizeof k, DYNAMIC, SEEN, 0x10000, 0, 0, 0);
    void *sums = buffer(sizeof k, 0, SEEN | UAV, 0, 0, 0, k), *back = buffer(16, 3, 0, 0x20000, 0, 0, 0);
    void *seen[2] = {list_view(7, parts, 0, 4), list_view(7, texels, FLOAT4, 4)}, *nothing[2] = {0, 0}, *any = list_view(8, sums, FLOAT, 4);
    void *lists = shader("lists", "ps_5_0", 15), *add = shader("add", "cs_5_0", 18);
    Mapped m = {0};
    for (int round = 0; round < 2; ++round) {
        check("not mapped", HRESULT_OF(c, 14, (void*, void*, u32, u32, u32, Mapped*), texels, 0, 4, 0, &m));
        for (int i = 0; i < 16; ++i) ((float*)m.data)[i] = i % 4 == 3 ? 1 : k[round ? 15 - i : i];
        VOID_OF(c, 15, (void*, void*, u32), texels, 0);
        VOID_OF(c, 8, (void*, u32, u32, void**), 2, 2, seen);
        draw(target, lists);
        VOID_OF(c, 8, (void*, u32, u32, void**), 2, 2, nothing);
        say("  %s: %x %x, %x %x\n", round ? "both anew" : "lists that a shader reads", texel(shown, RGBA, 0, 0), texel(shown, RGBA, 2, 0), texel(shown, RGBA, 5, 0), texel(shown, RGBA, 6, 0));
        float half[4] = {.8f, .8f, .8f, 1};
        Box part = {0, 0, 0, 16, 1, 1};
        VOID_OF(c, 48, (void*, void*, u32, const void*, const void*, u32, u32), parts, 0, &part, half, 0, 0);
    }
    // Buffers of 100000 elements: many phones' texel buffers end at 65536.
    enum { MANY = 100000 };
    static u8 bytes[MANY]; static u16 halves[MANY][4]; static u8 parts8[MANY][4]; static short shorts[MANY];
    bytes[3] = 0x33, bytes[70001] = 0x66, bytes[99998] = 0x99;
    halves[80000][0] = 0x3C00, halves[80000][1] = 0x3800, halves[80000][3] = 0x3C00;  // 1, 1/2, 0, 1
    parts8[90001][0] = 0x12, parts8[90001][1] = 0x34, parts8[90001][2] = 0x56, parts8[90001][3] = 0xFF;
    shorts[65537] = -2, shorts[65538] = 300, shorts[MANY - 1] = -32768;
    void* far[4] = {list_view(7, buffer(sizeof bytes, 0, SEEN, 0, 0, 0, bytes), 62, MANY), list_view(7, buffer(sizeof halves, 0, SEEN, 0, 0, 0, halves), 10, MANY),
                    list_view(7, buffer(sizeof parts8, 0, SEEN, 0, 0, 0, parts8), 28, MANY), list_view(7, buffer(sizeof shorts, 0, SEEN, 0, 0, 0, shorts), 59, MANY)};
    VOID_OF(c, 8, (void*, u32, u32, void**), 4, 4, far);
    draw(target, shader("distant", "ps_5_0", 15));
    say("  far into long lists: %x %x %x %x, outside of them: %x, how long: %x\n", texel(shown, RGBA, 0, 0), texel(shown, RGBA, 1, 0), texel(shown, RGBA, 2, 0), texel(shown, RGBA, 3, 0),
        texel(shown, RGBA, 4, 0), texel(shown, RGBA, 5, 0));
    VOID_OF(c, 33, (void*, u32, void**, void*), 0, 0, 0);
    VOID_OF(c, 69, (void*, void*, void*, u32), add, 0, 0);
    VOID_OF(c, 67, (void*, u32, u32, void**), 2, 1, seen);
    VOID_OF(c, 68, (void*, u32, u32, void**, const u32*), 1, 1, &any, 0);
    VOID_OF(c, 41, (void*, u32, u32, u32), 1, 1, 1), VOID_OF(c, 41, (void*, u32, u32, u32), 1, 1, 1);
    VOID_OF(c, 68, (void*, u32, u32, void**, const u32*), 1, 1, &none, 0);
    Box four = {0, 0, 0, 16, 1, 1};
    VOID_OF(c, 46, (void*, void*, u32, u32, u32, u32, void*, u32, const Box*), back, 0, 0, 0, 0, sums, 0, &four);
    check("not mapped", HRESULT_OF(c, 14, (void*, void*, u32, u32, u32, Mapped*), back, 0, 1, 0, &m));
    const float* f = m.data;
    say("  a list that a shader adds to twice, in hundredths: %d %d %d %d\n", (int)(f[0] * 100 + .5f), (int)(f[1] * 100 + .5f), (int)(f[2] * 100 + .5f), (int)(f[3] * 100 + .5f));
    VOID_OF(c, 15, (void*, void*, u32), back, 0);
}

// ---- video, and Direct3D 11.1 ----

// Texel (x, y) of a texture of 8 x 8 and this format, taken back to the processor.
static u32 texel(void* t, u32 format, u32 x, u32 y) {
    TextureDesc s = {8, 8, 1, 1, format, 1, 0, 3, 0, 0x20000, 0};
    void* p = 0;
    Mapped m = {0};
    check("no staging texture", HRESULT_OF(d, 5, (void*, const TextureDesc*, const void*, void**), &s, 0, &p));
    VOID_OF(c, 47, (void*, void*, void*), p, t);
    check("not mapped", HRESULT_OF(c, 14, (void*, void*, u32, u32, u32, Mapped*), p, 0, 1, 0, &m));
    const u8* at = (const u8*)m.data;
    u32 v = format == NV12 ? at[y * m.row + x] | at[(8 + y / 2) * m.row + (x & ~1u)] << 8 | at[(8 + y / 2) * m.row + (x | 1)] << 16
                           : *(const u32*)(at + y * m.row + x * 4);
    VOID_OF(c, 15, (void*, void*, u32), p, 0);
    HRESULT_OF(p, 2, (void*));
    return v;
}
static void* view_as(int create, void* of, u32 format) {  // of one of the two planes; the last three numbers are for 7 only
    ViewDesc v = {format, 4, {0, create == 7 ? 1 : 0, 0, 0}};
    void* o = 0;
    check("no view of a plane", HRESULT_OF(d, create, (void*, void*, const void*, void**), of, &v, &o));
    return o;
}
// The luma is 16 * y + x, the colour 128 + 16 * y + x and 200 - that, where x and y count its own texels.
static void frame(u8* to, u32 row) {
    for (u32 y = 0; y < 8; ++y)
        for (u32 x = 0; x < 8; ++x) to[y * row + x] = (u8)(16 * y + x);
    for (u32 y = 0; y < 4; ++y)
        for (u32 x = 0; x < 4; ++x) to[(8 + y) * row + 2 * x] = (u8)(128 + 16 * y + x), to[(8 + y) * row + 2 * x + 1] = (u8)(200 - 16 * y - x);
}
static void* video_shader;
static void video_is(const char* what, void* t) {  // two texels, as a shader sees both planes and as they come back
    void *seen[2] = {view_as(7, t, R8), view_as(7, t, RG8)}, *nothing[2] = {0, 0};
    VOID_OF(c, 33, (void*, u32, void**, void*), 1, &target, 0);
    VOID_OF(c, 8, (void*, u32, u32, void**), 0, 2, seen);
    draw(target, video_shader);
    VOID_OF(c, 8, (void*, u32, u32, void**), 0, 2, nothing);
    say("  %s: %x %x, a shader reads %x %x\n", what, texel(t, NV12, 1, 0), texel(t, NV12, 6, 5), texel(shown, RGBA, 1, 0) & 0xFFFFFF, texel(shown, RGBA, 6, 5) & 0xFFFFFF);
}
static void video(void) {
    static u8 bytes[16 * 12];
    TextureDesc t = {8, 8, 1, 1, NV12, 1, 0, 0, SEEN | TARGET, 0, 0}, in = {8, 8, 1, 1, NV12, 1, 0, 3, 0, 0x10000, 0};
    Data data = {bytes, 16, 16 * 12};
    void *made = 0, *copied = 0, *staging = 0;
    Mapped m = {0};
    video_shader = shader("video", "ps_4_0", 15);
    frame(bytes, 16);
    check("no NV12", HRESULT_OF(d, 5, (void*, const TextureDesc*, const void*, void**), &t, &data, &made));
    video_is("a picture of a camera's kind", made);
    // Written by the processor, in memory that it shares with the GPU or not: only then it is on its way there.
    check("no NV12 to write", HRESULT_OF(d, 5, (void*, const TextureDesc*, const void*, void**), &in, 0, &staging));
    check("no NV12", HRESULT_OF(d, 5, (void*, const TextureDesc*, const void*, void**), &t, 0, &copied));
    check("not mapped", HRESULT_OF(c, 14, (void*, void*, u32, u32, u32, Mapped*), staging, 0, 2, 0, &m));
    frame(m.data, m.row);
    VOID_OF(c, 15, (void*, void*, u32), staging, 0);
    VOID_OF(c, 47, (void*, void*, void*), copied, staging);
    video_is("written into a staging texture", copied);
    Box part = {4, 4, 0, 8, 8, 1};
    VOID_OF(c, 46, (void*, void*, u32, u32, u32, u32, void*, u32, const Box*), copied, 0, 0, 0, 0, made, 0, &part);
    video_is("its last quarter copied to the first", copied);
    for (u32 i = 0; i < sizeof bytes; ++i) bytes[i] = 0x55;
    VOID_OF(c, 48, (void*, void*, u32, const void*, const void*, u32, u32), copied, 0, &part, bytes, 16, 16 * 6);
    video_is("the last quarter renewed, 55", copied);
    clear(view_as(9, copied, R8), .2f, 0, 0, 0), clear(view_as(9, copied, RG8), .4f, .6f, 0, 0);
    video_is("both parts drawn to, 33 66 99", copied);
}
static void newer(void) {
    void *c1 = 0, *t = texture(RGBA, SEEN | TARGET, 0), *to = view(9, t), *staging = 0, *many = 0;
    TextureDesc in = {8, 8, 1, 1, RGBA, 1, 0, 3, 0, 0x30000, 0};
    Mapped m = {0};
    check("no staging texture", HRESULT_OF(d, 5, (void*, const TextureDesc*, const void*, void**), &in, 0, &staging));
    check("not mapped", HRESULT_OF(c, 14, (void*, void*, u32, u32, u32, Mapped*), staging, 0, 2, 0, &m));
    for (u32 y = 0; y < 8; ++y)
        for (u32 x = 0; x < 8; ++x) ((u32*)((u8*)m.data + y * m.row))[x] = 0xFF000000 | y << 8 | x;
    VOID_OF(c, 15, (void*, void*, u32), staging, 0);
    VOID_OF(c, 47, (void*, void*, void*), t, staging);
    say("  written into a staging texture: %x %x\n", texel(t, RGBA, 3, 0), texel(t, RGBA, 7, 7));
    check("no ID3D11DeviceContext1", HRESULT_OF(c, 0, (void*, const GUID*, void**), &kContext1, &c1));
    Box part = {0, 0, 0, 7, 7, 1};
    VOID_OF(c, 46, (void*, void*, u32, u32, u32, u32, void*, u32, const Box*), t, 0, 1, 1, 0, t, 0, &part);
    say("  a part copied over itself: %x %x %x\n", texel(t, RGBA, 0, 0), texel(t, RGBA, 1, 1), texel(t, RGBA, 7, 7));
    clear(to, 0, 0, 0, 1);
    static const float red[4] = {1, 0, 0, 1};
    static const Rect rects[2] = {{1, 1, 3, 3}, {5, 5, 20, 20}};
    VOID_OF(c1, 132, (void*, void*, const float*, const Rect*, u32), to, red, rects, 2);
    say("  two parts of a view cleared: %x %x %x %x\n", texel(t, RGBA, 1, 1), texel(t, RGBA, 3, 3), texel(t, RGBA, 7, 7), texel(t, RGBA, 4, 7));
    // One buffer with constants for two draws, 256 bytes apart.
    float k[128] = {.2f, .4f, .6f, 1};
    k[64] = .8f, k[65] = .6f, k[66] = .4f, k[67] = 1;
    BufferDesc b = {sizeof k, 0, 4};
    Data data = {k, 0, 0};
    check("no buffer", HRESULT_OF(d, 3, (void*, const BufferDesc*, const void*, void**), &b, &data, &many));
    u32 first = 16, count = 16;
    VOID_OF(c1, 123, (void*, u32, u32, void**, const u32*, const u32*), 0, 1, &many, &first, &count);
    draw(to, flat);
    say("  constants from the middle of a buffer: %x", texel(t, RGBA, 2, 2));
    VOID_OF(c, 16, (void*, u32, u32, void**), 0, 1, &many);
    draw(to, flat);
    say(", from its start: %x\n", texel(t, RGBA, 2, 2));
    VOID_OF(c, 16, (void*, u32, u32, void**), 0, 1, &constants);
    // Text as Direct2D draws it: the shader says of each colour how much of it the letter covers.
    BlendDesc desc = {0, 0, {{1, 16, 17, 1, 2, 1, 1, 15}}};
    void *state = 0, *letters = texture(RGBA, SEEN | TARGET, 0), *seen = view(7, letters);
    static const u32 texels[2] = {0xFF004080, 0xFFFF8040};
    Box one = {2, 2, 0, 4, 3, 1};
    clear(view(9, letters), 1, 1, 1, 1);
    VOID_OF(c, 48, (void*, void*, u32, const void*, const void*, u32, u32), letters, 0, &one, texels, 8, 8);
    clear(to, 1, 1, 1, 1);
    check("no blend state", HRESULT_OF(d, 20, (void*, const BlendDesc*, void**), &desc, &state));
    set_color(0, 0, 0, 1);
    VOID_OF(c, 35, (void*, void*, const float*, u32), state, 0, ~0u);
    VOID_OF(c, 8, (void*, u32, u32, void**), 0, 1, &seen);
    draw(to, shader("two", "ps_4_0", 15));
    VOID_OF(c, 8, (void*, u32, u32, void**), 0, 1, &none);
    VOID_OF(c, 35, (void*, void*, const float*, u32), 0, 0, ~0u);
    say("  black letters on white, by colour: %x %x %x\n", texel(t, RGBA, 2, 2), texel(t, RGBA, 3, 2), texel(t, RGBA, 5, 5));
    draw(to, shader("sad", "ps_5_0", 15));
    say("  sums of differences: %x\n", texel(t, RGBA, 2, 2));
}

// The buffers of a swap chain for the window manager change places with each present. A program draws to the first, and reads the
// others: the second to last is the frame that is on the screen.
static void present(void* chain, u32 flags) { check("not presented", HRESULT_OF(chain, 8, (void*, u32, u32), 0, flags)); }
static void chain(void) {
    struct { u32 w, h, format, stereo, samples, quality, usage, buffers, scaling, effect, alpha, flags; } desc = {8, 8, BGRA, 0, 1, 0, 0x20, 2, 0, 3, 3, 0};
    void *device = 0, *adapter = 0, *factory = 0, *chain = 0, *first = 0, *second = 0;
    check("no IDXGIDevice", HRESULT_OF(d, 0, (void*, const GUID*, void**), &kDxgiDevice, &device));
    check("no adapter", HRESULT_OF(device, 7, (void*, void**), &adapter));
    check("no IDXGIFactory2", HRESULT_OF(adapter, 6, (void*, const GUID*, void**), &kFactory2, &factory));
    check("no swap chain", HRESULT_OF(factory, 24, (void*, void*, const void*, void*, void**), d, &desc, 0, &chain));
    check("no first buffer", HRESULT_OF(chain, 9, (void*, u32, const GUID*, void**), 0, &kTexture, &first));
    check("no second buffer", HRESULT_OF(chain, 9, (void*, u32, const GUID*, void**), 1, &kTexture, &second));
    void* to = view(9, first);
    clear(to, 1, 0, 0, 1), present(chain, 0);
    say("  a frame shown, red: %x", pixel(second, BGRA));
    present(chain, 2);  // DXGI_PRESENT_DO_NOT_SEQUENCE: the same one again
    say(", shown again: %x", pixel(second, BGRA));
    clear(to, 0, 1, 0, 1), present(chain, 0);
    say(", the next, green: %x", pixel(second, BGRA));
    clear(to, 0, 0, 1, 1);
    Box part = {0, 0, 0, 8, 4, 1};
    VOID_OF(c, 46, (void*, void*, u32, u32, u32, u32, void*, u32, const Box*), first, 0, 0, 0, 0, second, 0, &part);
    present(chain, 0);
    say(", a part of it kept over blue: %x %x\n", texel(second, BGRA, 0, 0), texel(second, BGRA, 0, 7));
}

// ---- shared ----

enum { ROUNDS = 6 };
static HANDLE go, done;
static const char* const kNames[] = {"red", "green", "blue", "white", "yellow", "cyan"};
static u32 color(int i) { return 0xFF000000 | (i == 0 || i == 3 || i == 4 ? 0xFF0000 : 0) | (i == 1 || i > 2 ? 0xFF00 : 0) | (i == 2 || i == 3 || i == 5 ? 0xFF : 0); }
static void paint(void* to, int i, int by_shader) {
    u32 v = color(i);
    float r = (v >> 16 & 255) / 255, g = (v >> 8 & 255) / 255, b = (v & 255) / 255;
    if (!by_shader) return clear(to, r, g, b, 1);
    set_color(r, g, b, 1), draw(to, flat);
}
static void flush(void) { VOID_OF(c, 111, (void*)); }
static void acquire(void* mutex, u64 key) { check("not acquired", HRESULT_OF(mutex, 8, (void*, u64, u32), key, 10000)); }
static void release(void* mutex, u64 key) { check("not released", HRESULT_OF(mutex, 9, (void*, u64), key)); }

static void answer(int ok) {
    if (!ok) say("the other program does not answer\n"), ExitProcess(1);
}
// Without a mutex nothing says when WARP is done with a flush, so the maker reads the pixel first: then it is.
static void make(const u16* other) {
    static u16 line[200];
    void *plain = texture(BGRA, SEEN | TARGET, SHARED), *keyed = texture(BGRA, SEEN | TARGET, KEYED), *of[2] = {plain, keyed}, *mutex;
    void *to = view(9, plain), *to_keyed = view(9, keyed);
    check("no mutex", HRESULT_OF(keyed, 0, (void*, const GUID*, void**), &kKeyedMutex, &mutex));
    int n = 0;
    while (other[n]) line[n] = other[n], ++n;
    for (int k = 0; k < 2; ++k) {
        void* r;
        HANDLE h;
        check("no resource", HRESULT_OF(of[k], 0, (void*, const GUID*, void**), &kResource, &r));
        check("no handle", HRESULT_OF(r, 8, (void*, HANDLE*), &h));
        line[n++] = ' ', line[n++] = '#';
        for (int i = 28; i >= 0; i -= 4) line[n++] = L"0123456789abcdef"[(u32)(word)h >> i & 15];
    }
    line[n] = 0;
    acquire(mutex, 0);
    Startup su = {sizeof su};
    ProcessInfo pi = {0};
    if (!CreateProcessW(0, line, 0, 0, 1, 0, 0, 0, &su, &pi)) say("no second program: %d\n", GetLastError()), ExitProcess(1);
    for (int i = 0; i < ROUNDS; ++i) {
        paint(to, i, i & 1), flush(), pixel(plain, BGRA);
        SetEvent(go);
        answer(!WaitForSingleObject(done, 20000));
    }
    // The other way: the maker of the texture sees what the other program draws into it.
    void *mine = texture(BGRA, TARGET, 0), *to_mine = view(9, mine), *seen = view(7, plain);
    VOID_OF(c, 33, (void*, u32, void**, void*), 0, 0, 0);
    VOID_OF(c, 8, (void*, u32, u32, void**), 0, 1, &seen);
    for (int i = 0; i < 3; ++i) {
        SetEvent(go);
        answer(!WaitForSingleObject(done, 20000));
        draw(to_mine, copy);
        say("  the other draws %s, its maker sees it: %s\n", kNames[i], pixel(mine, BGRA) == color(i) ? "yes" : "NO");
    }
    VOID_OF(c, 8, (void*, u32, u32, void**), 0, 1, &none);
    // With a mutex there is nothing else to wait for.
    for (int i = 0; i < 3; ++i) {
        paint(to_keyed, i, 1);
        release(mutex, 1), acquire(mutex, 2);
        say("  behind a mutex: the other has answered with %s: %s\n", kNames[i + 3], pixel(keyed, BGRA) == color(i + 3) ? "yes" : "NO");
    }
    release(mutex, 0);
    SetEvent(go);
    if (WaitForSingleObject(pi.process, 20000)) say("the other program does not end\n");
}
static void look(u32 shared, u32 keyed) {
    say("  the other program draws with %s\n", start_device());
    void *t, *k, *mutex, *mine = texture(BGRA, TARGET, 0), *to = view(9, mine);
    check("not opened", HRESULT_OF(d, 28, (void*, HANDLE, const GUID*, void**), (HANDLE)(word)shared, &kTexture, &t));
    check("not opened", HRESULT_OF(d, 28, (void*, HANDLE, const GUID*, void**), (HANDLE)(word)keyed, &kTexture, &k));
    check("no mutex", HRESULT_OF(k, 0, (void*, const GUID*, void**), &kKeyedMutex, &mutex));
    void *seen = view(7, t), *into = view(9, t), *into_keyed = view(9, k);
    VOID_OF(c, 8, (void*, u32, u32, void**), 0, 1, &seen);
    for (int i = 0; i < ROUNDS; ++i) {
        answer(!WaitForSingleObject(go, 20000));
        if (i == 2 || i == 3) VOID_OF(c, 8, (void*, u32, u32, void**), 0, 1, &none), VOID_OF(c, 8, (void*, u32, u32, void**), 0, 1, &seen);
        if (i < 4) draw(to, copy);
        say("  %s, %s: %s\n", kNames[i], i < 2 ? "the view stays bound" : i < 4 ? "the view is bound again" : "copied",
            pixel(i < 4 ? mine : t, BGRA) == color(i) ? "seen" : "NOT SEEN");
        SetEvent(done);
    }
    VOID_OF(c, 8, (void*, u32, u32, void**), 0, 1, &none);
    for (int i = 0; i < 3; ++i) {
        answer(!WaitForSingleObject(go, 20000));
        paint(into, i, i & 1), flush(), pixel(t, BGRA);
        SetEvent(done);
    }
    for (int i = 0; i < 3; ++i) {
        acquire(mutex, 1);
        say("  behind a mutex: %s: %s\n", kNames[i], pixel(k, BGRA) == color(i) ? "seen" : "NOT SEEN");
        paint(into_keyed, i + 3, 1);
        release(mutex, 2);
    }
    // WARP's threads still draw. A process that ends without them waits for them for ever, as DllMain of d3d10warp.dll does.
    answer(!WaitForSingleObject(go, 20000));
}

// The kernel copies pictures for 32-bit programs (gpu::Escape::Copy). It must not take a range that is not all the program's.
static u32 copied(void* to, const void* from, u32 bytes) {
    u64 args[2] = {(word)to, (word)from};
    struct { u32 magic, op, a, b; u64 p; u32 link, pad; } e = {0x47544E50, 7, bytes, 0, (word)args, 0, 0};
    struct { u32 adapter, device, type, flags; void* data; u32 size, context; } k = {0x40000080, 0, 0, 0, &e, sizeof e, 0};
    u32 s = 0xC000000D;
    for (e.link = 1; e.link < 4 && s == 0xC000000D; ++e.link) s = NtGdiDdDDIEscape(&k);
    return s;
}
static void ranges(void) {
    u8 *a = VirtualAlloc(0, 0x20000, 0x2000, 4), *b = VirtualAlloc(0, 0x20000, 0x3000, 4);
    VirtualAlloc(a, 0x10000, 0x1000, 4);  // the second half is only reserved
    memset(a, 7, 0x10000);
    say("  the kernel copies 64 KB: %x, %d", copied(b, a, 0x10000), b[0xFFFF]);
    say("; one byte more than there is: %x", copied(b, a, 0x10001));
    say("; to where that is too much: %x", copied(a, b, 0x10001));
    say("; to an end beyond all memory: %x\n", copied(b, a, 0xFFFFFFFF));
}

void start(void) {
    const u16* line = GetCommandLineW();
    u32 h[2] = {0}, n = 0;
    while (*line && *line != ' ') ++line;
    while (*line == ' ') ++line;
    const u16* other = line;
    for (; *line && n < 2; ++line)
        if (*line == '#') {
            for (++line; *line && *line != ' '; ++line) h[n] = h[n] * 16 + (*line <= '9' ? *line - '0' : *line - 'a' + 10);
            ++n;
            if (!*line) break;
        }
    go = CreateEventW(0, 0, 0, L"gpu-test-go"), done = CreateEventW(0, 0, 0, L"gpu-test-done");
    if (n == 2) look(h[0], h[1]), ExitProcess(0);
    const char* by = start_device();
    say("drawn by %s\n", by);
    if (other[0] == 'c' && other[1] == 'h') chain(), ExitProcess(0);
    only_alpha();
    lists();
    video();
    newer();
    if (by[0] == 't') ranges();
    make(other);
    ExitProcess(0);
}
