// A small writer of SPIR-V modules (Khronos SPIR-V specification 1.5).
#pragma once
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

namespace spv {

using u32 = uint32_t;

enum Op : u32 {
    OpExtension = 10, OpExtInstImport = 11, OpExtInst = 12, OpMemoryModel = 14, OpEntryPoint = 15, OpExecutionMode = 16, OpCapability = 17,
    OpTypeVoid = 19, OpTypeBool = 20, OpTypeInt = 21, OpTypeFloat = 22, OpTypeVector = 23, OpTypeImage = 25, OpTypeSampler = 26,
    OpTypeSampledImage = 27, OpTypeArray = 28, OpTypeRuntimeArray = 29, OpTypeStruct = 30, OpTypePointer = 32, OpTypeFunction = 33,
    OpConstantTrue = 41, OpConstant = 43, OpConstantComposite = 44, OpConstantNull = 46, OpFunction = 54, OpFunctionParameter = 55,
    OpFunctionEnd = 56, OpFunctionCall = 57, OpVariable = 59, OpImageTexelPointer = 60, OpLoad = 61, OpStore = 62, OpAccessChain = 65,
    OpArrayLength = 68, OpDecorate = 71, OpMemberDecorate = 72, OpVectorExtractDynamic = 77, OpVectorShuffle = 79,
    OpCompositeConstruct = 80, OpCompositeExtract = 81, OpCompositeInsert = 82, OpSampledImage = 86, OpImageSampleImplicitLod = 87,
    OpImageSampleExplicitLod = 88, OpImageSampleDrefImplicitLod = 89, OpImageSampleDrefExplicitLod = 90, OpImageFetch = 95,
    OpImageGather = 96, OpImageDrefGather = 97, OpImageRead = 98, OpImageWrite = 99, OpImageQuerySizeLod = 103, OpImageQuerySize = 104,
    OpImageQueryLod = 105, OpImageQueryLevels = 106, OpImageQuerySamples = 107, OpConvertFToU = 109, OpConvertFToS = 110,
    OpConvertSToF = 111, OpConvertUToF = 112, OpBitcast = 124, OpSNegate = 126, OpFNegate = 127, OpIAdd = 128, OpFAdd = 129, OpISub = 130,
    OpFSub = 131, OpIMul = 132, OpFMul = 133, OpUDiv = 134, OpFDiv = 136, OpUMod = 137, OpVectorTimesScalar = 142, OpDot = 148,
    OpIAddCarry = 149, OpISubBorrow = 150, OpUMulExtended = 151, OpSMulExtended = 152, OpAny = 154, OpLogicalOr = 166, OpLogicalAnd = 167,
    OpLogicalNot = 168, OpSelect = 169, OpIEqual = 170, OpINotEqual = 171, OpUGreaterThan = 172, OpSGreaterThan = 173,
    OpUGreaterThanEqual = 174, OpSGreaterThanEqual = 175, OpULessThan = 176, OpSLessThan = 177, OpULessThanEqual = 178,
    OpSLessThanEqual = 179, OpFOrdEqual = 180, OpFUnordNotEqual = 183, OpFOrdLessThan = 184, OpFOrdGreaterThan = 186,
    OpFOrdGreaterThanEqual = 190, OpShiftRightLogical = 194, OpShiftRightArithmetic = 195, OpShiftLeftLogical = 196, OpBitwiseOr = 197,
    OpBitwiseXor = 198, OpBitwiseAnd = 199, OpNot = 200, OpBitFieldInsert = 201, OpBitFieldSExtract = 202, OpBitFieldUExtract = 203,
    OpBitReverse = 204, OpBitCount = 205, OpDPdx = 207, OpDPdy = 208, OpDPdxFine = 210, OpDPdyFine = 211, OpDPdxCoarse = 213,
    OpDPdyCoarse = 214, OpEmitVertex = 218, OpEndPrimitive = 219, OpEmitStreamVertex = 220, OpEndStreamPrimitive = 221,
    OpControlBarrier = 224, OpMemoryBarrier = 225, OpAtomicLoad = 227, OpAtomicStore = 228, OpAtomicExchange = 229,
    OpAtomicCompareExchange = 230, OpAtomicIAdd = 234, OpAtomicISub = 235, OpAtomicSMin = 236, OpAtomicUMin = 237, OpAtomicSMax = 238,
    OpAtomicUMax = 239, OpAtomicAnd = 240, OpAtomicOr = 241, OpAtomicXor = 242, OpLoopMerge = 246, OpSelectionMerge = 247, OpLabel = 248,
    OpBranch = 249, OpBranchConditional = 250, OpSwitch = 251, OpKill = 252, OpReturn = 253, OpUnreachable = 255,
    OpDemoteToHelperInvocation = 5380,
};
enum Storage : u32 { UniformConstant = 0, Input = 1, Uniform = 2, Output = 3, Workgroup = 4, Private = 6, Function = 7, StorageBuffer = 12 };
enum Decoration : u32 {
    Block = 2, ArrayStride = 6, BuiltIn = 11, NoPerspective = 13, Flat = 14, Patch = 15, Centroid = 16, Sample = 17, NonWritable = 24,
    NonReadable = 25, Stream = 29, Location = 30, Component = 31, Index = 32, Binding = 33, DescriptorSet = 34, Offset = 35, XfbBuffer = 36,
    XfbStride = 37, Coherent = 23, NoContraction = 42,
};
enum BuiltInValue : u32 {
    BPosition = 0, BPointSize = 1, BClipDistance = 3, BCullDistance = 4, BPrimitiveId = 7, BInvocationId = 8, BLayer = 9, BViewportIndex = 10,
    BTessLevelOuter = 11, BTessLevelInner = 12, BTessCoord = 13, BFragCoord = 15, BFrontFacing = 17, BSampleId = 18, BSamplePosition = 19,
    BSampleMask = 20, BFragDepth = 22, BWorkgroupId = 26, BLocalInvocationId = 27, BGlobalInvocationId = 28, BLocalInvocationIndex = 29,
    BVertexIndex = 42, BInstanceIndex = 43, BBaseVertex = 4424, BBaseInstance = 4425,
};
enum Glsl : u32 {
    Trunc = 3, RoundEven = 2, FAbs = 4, Floor = 8, Ceil = 9, Fract = 10, Sin = 13, Cos = 14, Exp2 = 29, Log2 = 30, Sqrt = 31,
    InverseSqrt = 32, UMin = 38, SMin = 39, UMax = 41, SMax = 42, Fma = 50, PackHalf2x16 = 58, UnpackHalf2x16 = 62, FindILsb = 73,
    FindSMsb = 74, FindUMsb = 75, InterpolateAtCentroid = 76, InterpolateAtSample = 77, InterpolateAtOffset = 78, NMin = 79, NMax = 80,
    NClamp = 81,
};

class Module {
public:
    u32 id() { return next_++; }

    void cap(u32 c) {
        if (caps_.count(c)) return;
        caps_[c] = 1;
        put(head_, OpCapability, {c});
    }
    void ext(const char* name) { put_text(exts_, OpExtension, {}, name); }

    // --- types and constants, one of each ---
    u32 type(Op op, std::initializer_list<u32> a) { return unique(op, 0, std::vector<u32>(a)); }
    u32 void_() { return type(OpTypeVoid, {}); }
    u32 bool_(u32 n = 1) { return n == 1 ? type(OpTypeBool, {}) : type(OpTypeVector, {bool_(), n}); }
    u32 f32(u32 n = 1) { return n == 1 ? type(OpTypeFloat, {32}) : type(OpTypeVector, {f32(), n}); }
    u32 uint(u32 n = 1) { return n == 1 ? type(OpTypeInt, {32, 0}) : type(OpTypeVector, {uint(), n}); }
    u32 sint(u32 n = 1) { return n == 1 ? type(OpTypeInt, {32, 1}) : type(OpTypeVector, {sint(), n}); }
    u32 pointer(Storage s, u32 t) { return type(OpTypePointer, {s, t}); }
    u32 array(u32 t, u32 n) { return type(OpTypeArray, {t, cu(n)}); }
    u32 cu(u32 v) { return unique(OpConstant, uint(), {v}); }
    u32 ci(int32_t v) { return unique(OpConstant, sint(), {u32(v)}); }
    u32 cf(float v) {
        u32 b;
        std::memcpy(&b, &v, 4);
        return unique(OpConstant, f32(), {b});
    }
    u32 constant(u32 t, const std::vector<u32>& parts) { return unique(OpConstantComposite, t, parts); }
    u32 splat(u32 scalar, u32 t, u32 n) { return n == 1 ? scalar : constant(t, std::vector<u32>(n, scalar)); }
    u32 null(u32 t) { return unique(OpConstantNull, t, {}); }
    // A struct or array type of its own, for decorations that must not be shared.
    u32 own_type(Op op, std::initializer_list<u32> a) {
        u32 r = id();
        std::vector<u32> w{r};
        w.insert(w.end(), a);
        put(types_, op, w);
        return r;
    }

    u32 global(Storage s, u32 t, u32 init = 0) {
        u32 p = pointer(s, t), r = id();
        if (init) put(types_, OpVariable, {p, r, s, init});
        else put(types_, OpVariable, {p, r, s});
        interface_.push_back(r);
        return r;
    }
    void decorate(u32 target, u32 what, std::initializer_list<u32> a = {}) {
        std::vector<u32> w{target, what};
        w.insert(w.end(), a);
        put(decor_, OpDecorate, w);
    }
    void decorate_member(u32 target, u32 member, u32 what, std::initializer_list<u32> a = {}) {
        std::vector<u32> w{target, member, what};
        w.insert(w.end(), a);
        put(decor_, OpMemberDecorate, w);
    }

    // --- code ---
    void put(Op op, std::initializer_list<u32> a) { put(code_, op, std::vector<u32>(a)); }
    void put(Op op, const std::vector<u32>& a) { put(code_, op, a); }
    u32 op(Op o, u32 t, std::initializer_list<u32> a) { return op(o, t, std::vector<u32>(a)); }
    u32 op(Op o, u32 t, const std::vector<u32>& a) {
        u32 r = id();
        std::vector<u32> w{t, r};
        w.insert(w.end(), a.begin(), a.end());
        put(code_, o, w);
        return r;
    }
    u32 glsl(Glsl f, u32 t, std::initializer_list<u32> a) {
        std::vector<u32> w{glsl_, u32(f)};
        w.insert(w.end(), a);
        return op(OpExtInst, t, w);
    }
    u32 own_pair(u32 t) { return type(OpTypeStruct, {t, t}); }
    // Puts a switch where its selector was computed, now that its cases are known.
    void insert_switch(size_t at, u32 selector, u32 merge, u32 def, const std::vector<std::pair<u32, u32>>& cases) {
        std::vector<u32> w, a{selector, def};
        for (auto& c : cases) a.push_back(c.first), a.push_back(c.second);
        put(w, OpSelectionMerge, {merge, 0});
        put(w, OpSwitch, a);
        code_.insert(code_.begin() + long(at), w.begin(), w.end());
    }
    void label(u32 l) { put(OpLabel, {l}); }
    size_t code_size() const { return code_.size(); }

    void mode(u32 m, std::initializer_list<u32> a = {}) {
        std::vector<u32> w{m};
        w.insert(w.end(), a);
        modes_.push_back(w);
    }

    std::vector<u32> finish(u32 model, u32 entry) {
        std::vector<u32> out{0x07230203, 0x00010500, 0, next_, 0};
        auto add = [&](const std::vector<u32>& v) { out.insert(out.end(), v.begin(), v.end()); };
        add(head_);
        add(exts_);
        std::vector<u32> w;
        put_text(w, OpExtInstImport, {glsl_}, "GLSL.std.450");
        put(w, OpMemoryModel, {0, 1});
        put_text(w, OpEntryPoint, {model, entry}, "main", interface_);
        for (auto& m : modes_) {
            std::vector<u32> x{entry};
            x.insert(x.end(), m.begin(), m.end());
            put(w, OpExecutionMode, x);
        }
        add(w);
        add(decor_);
        add(types_);
        add(code_);
        return out;
    }

private:
    static void put(std::vector<u32>& to, u32 op, const std::vector<u32>& a) {
        to.push_back(u32(a.size() + 1) << 16 | op);
        to.insert(to.end(), a.begin(), a.end());
    }
    static void put_text(std::vector<u32>& to, u32 op, std::vector<u32> a, const char* s, const std::vector<u32>& after = {}) {
        size_t n = std::strlen(s) / 4 + 1, at = a.size();
        a.resize(at + n);
        std::memcpy(&a[at], s, std::strlen(s));
        a.insert(a.end(), after.begin(), after.end());
        put(to, op, a);
    }
    u32 unique(Op op, u32 t, const std::vector<u32>& a) {
        std::vector<u32> key{u32(op), t};
        key.insert(key.end(), a.begin(), a.end());
        auto [it, fresh] = known_.try_emplace(key, 0);
        if (!fresh) return it->second;
        u32 r = id();
        known_[key] = r;
        std::vector<u32> w;
        if (t) w.push_back(t);
        w.push_back(r);
        w.insert(w.end(), a.begin(), a.end());
        put(types_, op, w);
        return r;
    }

    u32 next_ = 2;
    static constexpr u32 glsl_ = 1;
    std::map<u32, int> caps_;
    std::map<std::vector<u32>, u32> known_;
    std::vector<u32> head_, exts_, decor_, types_, code_, interface_;
    std::vector<std::vector<u32>> modes_;
};

}  // namespace spv
