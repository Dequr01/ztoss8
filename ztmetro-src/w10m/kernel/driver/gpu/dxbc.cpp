#include "dxbc.hpp"

#include <algorithm>
#include <array>

#include "spirv.hpp"

namespace dxbc {
namespace {

using namespace spv;

// Instructions, as the bytecode numbers them (D3D10_SB_OPCODE_TYPE, D3D11_SB_OPCODE_TYPE).
enum Code : u32 {
    ADD, AND, BREAK, BREAKC, CALL, CALLC, CASE, CONTINUE, CONTINUEC, CUT, DEFAULT, DERIV_RTX, DERIV_RTY, DISCARD, DIV, DP2, DP3, DP4, ELSE,
    EMIT, EMITTHENCUT, ENDIF, ENDLOOP, ENDSWITCH, EQ, EXP, FRC, FTOI, FTOU, GE, IADD, IF, IEQ, IGE, ILT, IMAD, IMAX, IMIN, IMUL, INE, INEG,
    ISHL, ISHR, ITOF, LABEL, LD, LD_MS, LOG, LOOP, LT, MAD, MIN, MAX, CUSTOMDATA, MOV, MOVC, MUL, NE, NOP, NOT, OR, RESINFO, RET, RETC,
    ROUND_NE, ROUND_NI, ROUND_PI, ROUND_Z, RSQ, SAMPLE, SAMPLE_C, SAMPLE_C_LZ, SAMPLE_L, SAMPLE_D, SAMPLE_B, SQRT, SWITCH, SINCOS, UDIV, ULT,
    UGE, UMUL, UMAD, UMAX, UMIN, USHR, UTOF, XOR, DCL_RESOURCE, DCL_CONSTANT_BUFFER, DCL_SAMPLER, DCL_INDEX_RANGE, DCL_GS_OUTPUT_TOPOLOGY,
    DCL_GS_INPUT, DCL_MAX_VERTICES, DCL_INPUT, DCL_INPUT_SGV, DCL_INPUT_SIV, DCL_INPUT_PS, DCL_INPUT_PS_SGV, DCL_INPUT_PS_SIV, DCL_OUTPUT,
    DCL_OUTPUT_SGV, DCL_OUTPUT_SIV, DCL_TEMPS, DCL_INDEXABLE_TEMP, DCL_GLOBAL_FLAGS, RESERVED0, LOD, GATHER4, SAMPLE_POS, SAMPLE_INFO,
    RESERVED1, HS_DECLS, HS_CONTROL_POINT_PHASE, HS_FORK_PHASE, HS_JOIN_PHASE, EMIT_STREAM, CUT_STREAM, EMITTHENCUT_STREAM, INTERFACE_CALL,
    BUFINFO, DERIV_RTX_COARSE, DERIV_RTX_FINE, DERIV_RTY_COARSE, DERIV_RTY_FINE, GATHER4_C, GATHER4_PO, GATHER4_PO_C, RCP, F32TOF16,
    F16TOF32, UADDC, USUBB, COUNTBITS, FIRSTBIT_HI, FIRSTBIT_LO, FIRSTBIT_SHI, UBFE, IBFE, BFI, BFREV, SWAPC, DCL_STREAM, DCL_FUNCTION_BODY,
    DCL_FUNCTION_TABLE, DCL_INTERFACE, DCL_INPUT_CONTROL_POINTS, DCL_OUTPUT_CONTROL_POINTS, DCL_TESS_DOMAIN, DCL_TESS_PARTITIONING,
    DCL_TESS_OUTPUT_PRIMITIVE, DCL_HS_MAX_TESSFACTOR, DCL_HS_FORK_INSTANCES, DCL_HS_JOIN_INSTANCES, DCL_THREAD_GROUP, DCL_UAV_TYPED,
    DCL_UAV_RAW, DCL_UAV_STRUCTURED, DCL_TGSM_RAW, DCL_TGSM_STRUCTURED, DCL_RESOURCE_RAW, DCL_RESOURCE_STRUCTURED, LD_UAV_TYPED,
    STORE_UAV_TYPED, LD_RAW, STORE_RAW, LD_STRUCTURED, STORE_STRUCTURED, ATOMIC_AND, ATOMIC_OR, ATOMIC_XOR, ATOMIC_CMP_STORE, ATOMIC_IADD,
    ATOMIC_IMAX, ATOMIC_IMIN, ATOMIC_UMAX, ATOMIC_UMIN, IMM_ALLOC, IMM_CONSUME, IMM_IADD, IMM_AND, IMM_OR, IMM_XOR, IMM_EXCH, IMM_CMP_EXCH,
    IMM_IMAX, IMM_IMIN, IMM_UMAX, IMM_UMIN, SYNC, EVAL_SNAPPED = 203, EVAL_SAMPLE_INDEX, EVAL_CENTROID, DCL_GS_INSTANCES,
    MSAD = 213,
};
static_assert(SYNC == 190 && LD_RAW == 165 && DCL_RESOURCE == 88 && LOD == 108 && DCL_THREAD_GROUP == 155);

enum Operands : u32 {
    TEMP, INPUT, OUTPUT, INDEXABLE_TEMP, IMMEDIATE32, IMMEDIATE64, SAMPLER, RESOURCE, CONSTANT_BUFFER, IMMEDIATE_CONSTANT_BUFFER, LABEL_,
    INPUT_PRIMITIVEID, OUTPUT_DEPTH, NUL, RASTERIZER, OUTPUT_COVERAGE_MASK, STREAM, FUNCTION_BODY, FUNCTION_TABLE, INTERFACE, FUNCTION_INPUT,
    FUNCTION_OUTPUT, OUTPUT_CONTROL_POINT_ID, INPUT_FORK_INSTANCE_ID, INPUT_JOIN_INSTANCE_ID, INPUT_CONTROL_POINT, OUTPUT_CONTROL_POINT,
    INPUT_PATCH_CONSTANT, INPUT_DOMAIN_POINT, THIS_POINTER, UNORDERED_ACCESS_VIEW, THREAD_GROUP_SHARED_MEMORY, INPUT_THREAD_ID,
    INPUT_THREAD_GROUP_ID, INPUT_THREAD_ID_IN_GROUP, INPUT_COVERAGE_MASK, INPUT_THREAD_ID_IN_GROUP_FLATTENED, INPUT_GS_INSTANCE_ID,
    OUTPUT_DEPTH_GREATER_EQUAL, OUTPUT_DEPTH_LESS_EQUAL,
};

// System values (D3D10_SB_NAME).
enum Name : u32 {
    N_POSITION = 1, N_CLIP, N_CULL, N_LAYER, N_VIEWPORT, N_VERTEX_ID, N_PRIMITIVE_ID, N_INSTANCE_ID, N_FRONT_FACE, N_SAMPLE_INDEX,
    N_QUAD_U0, N_QUAD_V0, N_QUAD_U1, N_QUAD_V1, N_QUAD_IN_U, N_QUAD_IN_V, N_TRI_U, N_TRI_V, N_TRI_W, N_TRI_IN, N_LINE_DETAIL, N_LINE_DENSITY,
};

enum T : u8 { F, I, U };  // how an instruction reads or writes its registers

struct Index {
    u32 imm = 0;
    bool relative = false;
    u32 rel_type = 0, rel_reg = 0, rel_sub = 0, rel_comp = 0;  // a component of r# or x#[]
};
struct Operand {
    u32 type = NUL;
    u32 comps = 4;                      // 0, 1 or 4
    u32 mode = 0;                       // 0 mask, 1 swizzle, 2 one component
    u32 mask = 0xF;
    std::array<u8, 4> swizzle{0, 1, 2, 3};
    bool neg = false, abs = false;
    u32 dims = 0;
    Index idx[3];
    u32 imm[4] = {};
};

int count(u32 mask) { return __builtin_popcount(mask); }

struct Failure {
    std::string why;
};

// What an element of a typed buffer is made of. Part: a number that stands for a part of one.
struct Texel {
    u8 count = 0, bits = 0;
    enum Kind : u8 { Float, Part, Unsigned, Signed } kind = Float;
};
Texel texel(u32 format) {
    switch (format) {
    case 2: return {4, 32, Texel::Float};
    case 3: return {4, 32, Texel::Unsigned};
    case 4: return {4, 32, Texel::Signed};
    case 6: return {3, 32, Texel::Float};
    case 7: return {3, 32, Texel::Unsigned};
    case 8: return {3, 32, Texel::Signed};
    case 10: return {4, 16, Texel::Float};
    case 11: return {4, 16, Texel::Part};
    case 12: return {4, 16, Texel::Unsigned};
    case 14: return {4, 16, Texel::Signed};
    case 16: return {2, 32, Texel::Float};
    case 17: return {2, 32, Texel::Unsigned};
    case 18: return {2, 32, Texel::Signed};
    case 28: return {4, 8, Texel::Part};
    case 30: return {4, 8, Texel::Unsigned};
    case 32: return {4, 8, Texel::Signed};
    case 34: return {2, 16, Texel::Float};
    case 35: return {2, 16, Texel::Part};
    case 36: return {2, 16, Texel::Unsigned};
    case 38: return {2, 16, Texel::Signed};
    case 41: return {1, 32, Texel::Float};
    case 42: return {1, 32, Texel::Unsigned};
    case 43: return {1, 32, Texel::Signed};
    case 49: return {2, 8, Texel::Part};
    case 50: return {2, 8, Texel::Unsigned};
    case 52: return {2, 8, Texel::Signed};
    case 54: return {1, 16, Texel::Float};
    case 56: return {1, 16, Texel::Part};
    case 57: return {1, 16, Texel::Unsigned};
    case 59: return {1, 16, Texel::Signed};
    case 61: return {1, 8, Texel::Part};
    case 62: return {1, 8, Texel::Unsigned};
    case 64: return {1, 8, Texel::Signed};
    }
    return {};
}

class Translator {
public:
    Translator(const u32* code, u32 words, const Key& key, u32 set, Info& info) : code_(code), end_(words), key_(key), set_(set), info_(info) {}

    std::vector<u32> run() {
        stage_ = Stage(code_[0] >> 16);
        info_ = {};
        info_.stage = stage_;
        end_ = std::min(end_, code_[1]);
        m_.cap(1);  // Shader
        prescan();
        at_ = 2;
        while (at_ < end_) instruction();
        close_function();
        return entry();
    }

    std::string error;

private:
    Module m_;
    const u32* code_;
    u32 end_, at_ = 0;
    const Key& key_;
    u32 set_;
    Info& info_;
    Stage stage_;

    // --- what was declared ---
    struct Resource {
        Kind kind = Kind::Texture;
        Dim dim = Unknown;
        T t = F;
        u32 image = 0, var = 0, stride = 0, large = 0;  // large: the format of a typed buffer that is read as words
        u32 counter = 0;
    };
    std::map<u32, u32> cbs_, samplers_;
    std::map<u32, Resource> srvs_, uavs_, groups_;
    std::map<u32, u32> uav_use_;  // 1 read, 2 atomic, 4 its counter
    u32 icb_ = 0;
    bool calls_ = false;
    bool index_in_ = false, index_out_ = false, index_pc_ = false;

    // --- registers ---
    struct Reg {
        u32 var = 0;          // where the shader reads or writes it
        Storage storage = Private;
        u32 link = 0;         // its Input or Output variable
        u32 link_type = 0;    // F, I or U
        u32 mode = 0;         // interpolation
        struct System { u32 name, mask; };
        std::vector<System> system;
    };
    std::map<u32, Reg> in_, out_, pc_;  // pc: patch constants
    u32 in_array_ = 0, out_array_ = 0;
    u32 vertices_ = 0;                  // of an input primitive or patch
    std::map<u32, u32> builtin_;        // variables
    std::map<u32, u32> special_;        // operand type -> private or input variable (vec4 or scalar uint)
    u32 depth_ = 0, mask_ = 0;
    std::vector<std::pair<u32, StreamOut>> so_;

    // --- functions ---
    u32 temps_n_ = 0;
    std::vector<u32> temps_;
    struct IndexTemp { u32 size = 0, var = 0; };
    std::map<u32, IndexTemp> x_;
    bool in_function_ = false, open_ = false;
    std::vector<u32> bodies_;           // the functions the entry point calls, in order
    std::map<u32, u32> labels_;
    struct Phase { u32 fn, instances; bool control; };
    std::vector<Phase> phases_;
    u32 phase_ = 0;                     // HS_*_PHASE
    u32 phase_instances_ = 1;
    u32 instance_ = 0;                  // private variable: fork or join instance

    struct Nest {
        enum { If, Loop, Switch } kind = If;
        u32 merge = 0, other = 0, header = 0;
        bool has_else = false;
        size_t patch = 0;               // Switch: where its instruction goes
        u32 selector = 0, def = 0;
        std::vector<std::pair<u32, u32>> cases;
        size_t last_case = 0;           // the code size right after a case label
        u32 last_label = 0;
    };
    std::vector<Nest> blocks_;

    // --- tessellation and geometry ---
    u32 tess_domain_ = 0, tess_part_ = 0, tess_out_ = 0, out_points_ = 0, gs_out_ = 0, gs_max_ = 0, gs_in_ = 0, gs_instances_ = 1;
    u32 early_z_ = 0;

    [[noreturn]] void fail(const std::string& s) { throw Failure{s}; }

    // ---- reading ----

    static u32 opcode(u32 t) { return t & 0x7FF; }
    u32 length(u32 at) const {
        u32 t = code_[at];
        return opcode(t) == CUSTOMDATA ? std::max(2u, code_[at + 1]) : std::max(1u, t >> 24 & 0x7F);
    }

    void prescan() {
        for (u32 at = 2; at < end_; at += length(at)) {
            u32 op = opcode(code_[at]);
            if (op == CALL || op == CALLC || op == LABEL) calls_ = true;
            if (op == DCL_INDEX_RANGE) {
                u32 save = at_;
                at_ = at + 1;
                Operand o = operand();
                at_ = save;
                if (o.type == INPUT || o.type == INPUT_CONTROL_POINT) index_in_ = true;
                else if (o.type == OUTPUT) (stage_ == Stage::Hull ? index_pc_ : index_out_) = true;
                else if (o.type == INPUT_PATCH_CONSTANT) index_pc_ = true;
            }
            u32 use = op == LD_UAV_TYPED ? 1 : op >= ATOMIC_AND && op <= IMM_UMIN && op != IMM_ALLOC && op != IMM_CONSUME ? 2 : 0;
            if (op == IMM_ALLOC || op == IMM_CONSUME) {
                u32 save = at_;
                at_ = at + 1;
                skip_extended(code_[at]);
                operand();
                uav_use_[operand().idx[0].imm] |= 4;
                at_ = save;
            }
            if (use) {
                u32 save = at_;
                at_ = at + 1;
                skip_extended(code_[at]);
                int n = op == LD_UAV_TYPED ? 3 : op >= IMM_IADD ? 2 : 1;
                for (int i = 0; i < n; ++i) {
                    Operand o = operand();
                    if (o.type == UNORDERED_ACCESS_VIEW) uav_use_[o.idx[0].imm] |= use;
                }
                at_ = save;
            }
        }
    }
    void skip_extended(u32 t) {
        while (t >> 31) t = code_[at_++];
    }

    Operand operand() {
        Operand o;
        u32 t = code_[at_++];
        u32 nc = t & 3;
        o.comps = nc == 0 ? 0 : nc == 1 ? 1 : 4;
        o.mode = t >> 2 & 3;
        o.type = t >> 12 & 0xFF;
        o.dims = t >> 20 & 3;
        if (o.comps == 4) {
            if (o.mode == 0) o.mask = t >> 4 & 0xF;
            else if (o.mode == 1) for (int i = 0; i < 4; ++i) o.swizzle[i] = t >> (4 + 2 * i) & 3;
            else o.swizzle.fill(t >> 4 & 3);
        } else {
            o.mask = 1;
            o.swizzle.fill(0);
        }
        for (u32 e = t; e >> 31;) {
            e = code_[at_++];
            if ((e & 0x3F) == 1) {
                u32 mod = e >> 6 & 0xFF;
                o.neg = mod & 1;
                o.abs = mod & 2;
            }
        }
        if (o.type == IMMEDIATE32) {
            if (o.comps == 4) for (int i = 0; i < 4; ++i) o.imm[i] = code_[at_++];
            else for (u32 v = code_[at_++], i = 0; i < 4; ++i) o.imm[i] = v;
            if (o.comps == 4 && o.mode == 0) o.swizzle = {0, 1, 2, 3};
            return o;
        }
        if (o.type == IMMEDIATE64) fail("double precision");
        for (u32 d = 0; d < o.dims; ++d) {
            u32 rep = t >> (22 + 3 * d) & 7;
            Index& x = o.idx[d];
            if (rep == 0 || rep == 3) x.imm = code_[at_++];
            else if (rep == 1 || rep == 4) x.imm = code_[at_ + 1], at_ += 2;
            if (rep >= 2) {
                Operand r = operand();
                x.relative = true;
                x.rel_type = r.type;
                x.rel_reg = r.idx[0].imm;
                x.rel_sub = r.idx[1].imm;
                x.rel_comp = r.swizzle[0];
                if (r.type != TEMP && r.type != INDEXABLE_TEMP) fail("an index that is not a temporary register");
                if (r.type == INDEXABLE_TEMP && r.idx[1].relative) fail("an index of an index");
            }
        }
        return o;
    }

    // ---- types ----

    u32 type(T t, int n) { return t == F ? m_.f32(n) : t == I ? m_.sint(n) : m_.uint(n); }
    u32 as(u32 v, T from, T to, int n) { return from == to ? v : m_.op(OpBitcast, type(to, n), {v}); }
    u32 number(u32 bits, T t) { return t == F ? float_bits(bits) : t == I ? m_.ci(int32_t(bits)) : m_.cu(bits); }
    u32 float_bits(u32 bits) {
        float v;
        std::memcpy(&v, &bits, 4);
        return m_.cf(v);
    }
    u32 fs(float v, int n) { return m_.splat(m_.cf(v), m_.f32(n), n); }
    u32 us(u32 v, int n) { return m_.splat(m_.cu(v), m_.uint(n), n); }
    u32 is(int32_t v, int n) { return m_.splat(m_.ci(v), m_.sint(n), n); }
    u32 vec(const std::vector<u32>& parts, T t) {
        return parts.size() == 1 ? parts[0] : m_.op(OpCompositeConstruct, type(t, int(parts.size())), parts);
    }
    u32 part(u32 v, u32 c, T t) { return m_.op(OpCompositeExtract, type(t, 1), {v, c}); }

    // ---- functions and blocks ----

    void begin() {  // the first instruction of a function
        if (in_function_) {
            if (!open_) {  // after a break or return: nobody gets here, but it has to be a block
                m_.label(m_.id());
                open_ = true;
            }
            return;
        }
        u32 fn = m_.id();
        start_function(fn);
        if (stage_ == Stage::Hull) phases_.push_back({fn, phase_instances_, phase_ == HS_CONTROL_POINT_PHASE});
        else bodies_.push_back(fn);
    }
    void start_function(u32 fn) {
        u32 v = m_.void_();
        m_.put(OpFunction, {v, fn, 0, m_.type(OpTypeFunction, {v})});
        m_.label(m_.id());
        in_function_ = open_ = true;
        if (calls_ && !temps_.empty()) return;
        temps_.assign(temps_n_, 0);
        for (u32& t : temps_) t = local(m_.f32(4));
        for (auto& [i, x] : x_) x.var = local(m_.array(m_.f32(4), x.size));
    }
    u32 local(u32 t) {
        if (calls_) return m_.global(Private, t);  // subroutines share them
        u32 p = m_.pointer(Function, t), r = m_.id();
        m_.put(OpVariable, {p, r, Function});
        return r;
    }
    Storage local_storage() const { return calls_ ? Private : Function; }
    void close_function() {
        if (!in_function_) return;
        if (open_) m_.put(OpReturn, {});
        m_.put(OpFunctionEnd, {});
        in_function_ = open_ = false;
        blocks_.clear();
    }
    void branch(u32 to) {
        if (open_) m_.put(OpBranch, {to});
        open_ = false;
    }
    void label(u32 l) {
        m_.label(l);
        open_ = true;
    }

    // ---- operands ----

    u32 index(const Index& x) {
        if (!x.relative) return m_.cu(x.imm);
        u32 p;
        if (x.rel_type == TEMP) {
            p = m_.op(OpAccessChain, m_.pointer(local_storage(), m_.f32()), {temp(x.rel_reg), m_.cu(x.rel_comp)});
        } else {
            p = m_.op(OpAccessChain, m_.pointer(local_storage(), m_.f32()), {x_[x.rel_reg].var, m_.cu(x.rel_sub), m_.cu(x.rel_comp)});
        }
        u32 v = m_.op(OpBitcast, m_.uint(), {m_.op(OpLoad, m_.f32(), {p})});
        return x.imm ? m_.op(OpIAdd, m_.uint(), {v, m_.cu(x.imm)}) : v;
    }
    u32 temp(u32 i) {
        if (i >= temps_.size()) fail("a temporary register that was not declared");
        return temps_[i];
    }

    struct Place {
        u32 pointer = 0;  // to a vector of four
        Storage storage = Private;
        T t = F;
        u32 value = 0;    // or this scalar, in every component
    };

    u32 patch_vertex(const Index& x) { return index(x); }

    Place place(const Operand& o) {
        Place p;
        auto chain = [&](u32 var, Storage s, std::vector<u32> path) {
            std::vector<u32> a{var};
            a.insert(a.end(), path.begin(), path.end());
            p.pointer = m_.op(OpAccessChain, m_.pointer(s, m_.f32(4)), a);
            p.storage = s;
        };
        switch (o.type) {
        case TEMP:
            p.pointer = temp(o.idx[0].imm);
            p.storage = local_storage();
            return p;
        case INDEXABLE_TEMP: chain(x_[o.idx[0].imm].var, local_storage(), {index(o.idx[1])}); return p;
        case CONSTANT_BUFFER: {
            auto it = cbs_.find(o.idx[0].imm);
            if (it == cbs_.end()) fail("a constant buffer that was not declared");
            chain(it->second, Uniform, {m_.cu(0), index(o.idx[1])});
            return p;
        }
        case IMMEDIATE_CONSTANT_BUFFER: chain(icb_, Private, {index(o.idx[0])}); return p;
        case INPUT:
        case INPUT_CONTROL_POINT: {
            if (o.dims == 2) {  // [vertex][register]
                if (o.idx[1].relative) {
                    if (!in_array_) fail("indexed inputs");
                    chain(in_array_, Private, {index(o.idx[0]), index(o.idx[1])});
                    return p;
                }
                chain(input(o.idx[1].imm).link, Input, {index(o.idx[0])});
                return p;
            }
            if (in_array_) {
                chain(in_array_, Private, {index(o.idx[0])});
                return p;
            }
            Reg& r = input(o.idx[0].imm);
            p.pointer = r.var;
            p.storage = r.storage;
            return p;
        }
        case OUTPUT_CONTROL_POINT: chain(output(o.idx[1].imm).link, Output, {index(o.idx[0])}); return p;
        case INPUT_PATCH_CONSTANT:
            if (index_pc_) chain(patch_array(), Private, {index(o.idx[0])});
            else p.pointer = patch(o.idx[0].imm);
            return p;
        case OUTPUT: {
            if (stage_ == Stage::Hull && phase_ != HS_CONTROL_POINT_PHASE) {
                if (index_pc_) chain(patch_array(), Private, {index(o.idx[0])});
                else p.pointer = patch(o.idx[0].imm);
                return p;
            }
            if (out_array_) {
                chain(out_array_, Private, {index(o.idx[0])});
                return p;
            }
            Reg& r = output(o.idx[0].imm);
            if (stage_ == Stage::Hull) chain(r.link, Output, {invocation()});
            else p.pointer = r.var, p.storage = r.storage;
            return p;
        }
        case INPUT_DOMAIN_POINT:
        case INPUT_THREAD_ID:
        case INPUT_THREAD_GROUP_ID:
        case INPUT_THREAD_ID_IN_GROUP: p.pointer = special_[o.type]; return p;
        case OUTPUT_CONTROL_POINT_ID: p.value = invocation(); p.t = U; return p;
        case INPUT_FORK_INSTANCE_ID:
        case INPUT_JOIN_INSTANCE_ID: p.value = m_.op(OpLoad, m_.uint(), {instance()}); p.t = U; return p;
        case INPUT_PRIMITIVEID: p.value = builtin_uint(BPrimitiveId); p.t = U; return p;
        case INPUT_GS_INSTANCE_ID: p.value = invocation(); p.t = U; return p;
        case INPUT_THREAD_ID_IN_GROUP_FLATTENED: p.value = builtin_uint(BLocalInvocationIndex); p.t = U; return p;
        case INPUT_COVERAGE_MASK: {
            u32 v = builtin(BSampleMask, Input, m_.array(m_.sint(), 1), true);
            u32 q = m_.op(OpAccessChain, m_.pointer(Input, m_.sint()), {v, m_.cu(0)});
            p.value = m_.op(OpBitcast, m_.uint(), {m_.op(OpLoad, m_.sint(), {q})});
            p.t = U;
            return p;
        }
        }
        fail("operand type " + std::to_string(o.type));
    }

    // The components of a source an instruction with this mask reads, with its modifiers.
    u32 src(const Operand& o, u32 mask, T t) {
        int n = count(mask);
        u32 c[4], k = 0;
        for (u32 i = 0; i < 4; ++i)
            if (mask >> i & 1) c[k++] = o.swizzle[i];
        u32 v;
        T have = t;
        if (o.type == IMMEDIATE32) {
            std::vector<u32> parts;
            for (int i = 0; i < n; ++i) parts.push_back(number(o.imm[o.comps == 4 ? c[i] : 0], t));
            v = n == 1 ? parts[0] : m_.constant(type(t, n), parts);
        } else {
            Place p = place(o);
            have = p.t;
            if (p.value) {
                v = n == 1 ? p.value : m_.op(OpCompositeConstruct, type(p.t, n), std::vector<u32>(n, p.value));
            } else if (n == 1) {
                u32 q = m_.op(OpAccessChain, m_.pointer(p.storage, m_.f32()), {p.pointer, m_.cu(c[0])});
                v = m_.op(OpLoad, m_.f32(), {q});
            } else {
                v = m_.op(OpLoad, m_.f32(4), {p.pointer});
                bool whole = n == 4 && c[0] == 0 && c[1] == 1 && c[2] == 2 && c[3] == 3;
                if (!whole) {
                    std::vector<u32> a{v, v};
                    a.insert(a.end(), c, c + n);
                    v = m_.op(OpVectorShuffle, m_.f32(n), a);
                }
            }
            v = as(v, have, t, n);
        }
        if (o.abs) v = m_.glsl(FAbs, type(F, n), {t == F ? v : as(v, t, F, n)}), v = as(v, F, t, n);
        if (o.neg) v = t == F ? m_.op(OpFNegate, type(F, n), {v}) : m_.op(OpSNegate, type(t, n), {v});
        return v;
    }
    u32 scalar(const Operand& o, T t) { return src(o, 1, t); }

    void store(const Operand& o, u32 v, T t, bool saturate = false) {
        if (o.type == NUL) return;
        int n = count(o.mask);
        if (saturate) v = m_.glsl(NClamp, type(F, n), {v, fs(0, n), fs(1, n)});
        if (o.type == OUTPUT_DEPTH || o.type == OUTPUT_DEPTH_GREATER_EQUAL || o.type == OUTPUT_DEPTH_LESS_EQUAL) {
            m_.put(OpStore, {depth_, as(v, t, F, 1)});
            return;
        }
        if (o.type == OUTPUT_COVERAGE_MASK) {
            u32 q = m_.op(OpAccessChain, m_.pointer(Output, m_.sint()), {mask_, m_.cu(0)});
            m_.put(OpStore, {q, as(v, t, I, 1)});
            return;
        }
        v = as(v, t, F, n);
        Place p = place(o);
        if (!p.pointer) fail("a destination that cannot be written");
        if (n == 4) {
            m_.put(OpStore, {p.pointer, v});
        } else if (n == 1) {
            u32 q = m_.op(OpAccessChain, m_.pointer(p.storage, m_.f32()), {p.pointer, m_.cu(u32(__builtin_ctz(o.mask)))});
            m_.put(OpStore, {q, v});
        } else {
            u32 old = m_.op(OpLoad, m_.f32(4), {p.pointer});
            std::vector<u32> a{old, v};
            for (u32 i = 0, k = 4; i < 4; ++i) a.push_back(o.mask >> i & 1 ? k++ : i);
            m_.put(OpStore, {p.pointer, m_.op(OpVectorShuffle, m_.f32(4), a)});
        }
    }
    // A result of four components, through the swizzle of the resource it came from.
    void store4(const Operand& to, const Operand& res, u32 v, T t) {
        if (to.type == NUL) return;
        std::vector<u32> a{v, v};
        for (u32 i = 0; i < 4; ++i)
            if (to.mask >> i & 1) a.push_back(res.swizzle[i]);
        int n = count(to.mask);
        store(to, n == 1 ? part(v, a[2], t) : m_.op(OpVectorShuffle, type(t, n), a), t);
    }

    // ---- inputs and outputs ----

    u32 builtin(u32 b, Storage s, u32 t, bool flat = false) {
        u32& v = builtin_[b | u32(s) << 16];
        if (!v) {
            v = m_.global(s, t);
            m_.decorate(v, BuiltIn, {b});
            if (flat && stage_ == Stage::Pixel && s == Input) m_.decorate(v, Flat);
        }
        return v;
    }
    u32 builtin_uint(u32 b) {
        u32 v = builtin(b, Input, m_.sint(), true);
        if (b == BPrimitiveId && stage_ == Stage::Pixel) m_.cap(2);  // Geometry
        return m_.op(OpBitcast, m_.uint(), {m_.op(OpLoad, m_.sint(), {v})});
    }
    u32 invocation() { return builtin_uint(BInvocationId); }
    u32 instance() {
        if (!instance_) instance_ = m_.global(Private, m_.uint());
        return instance_;
    }

    bool arrayed_input() const { return stage_ == Stage::Geometry || stage_ == Stage::Hull || stage_ == Stage::Domain; }

    Reg& input(u32 i) {
        Reg& r = in_[i];
        if (r.var || r.link) return r;
        T t = stage_ == Stage::Vertex && i < 32 ? T(key_.in[i] == 1 ? U : key_.in[i] == 2 ? I : F) : F;
        r.link_type = t;
        if (r.system.empty() || arrayed_input()) {
            u32 ty = type(t, 4);
            if (arrayed_input()) ty = m_.array(ty, std::max(vertices_, 1u));
            r.link = m_.global(Input, ty);
            m_.decorate(r.link, Location, {i});
            info_.inputs |= 1u << (i & 31);
            if (stage_ == Stage::Pixel) interpolation(r.link, r.mode);
        }
        if (r.system.empty() && t == F && !index_in_) {
            r.var = r.link;
            r.storage = Input;
        } else if (!arrayed_input()) {
            r.var = m_.global(Private, m_.f32(4));
        }
        return r;
    }
    void interpolation(u32 var, u32 mode) {
        if (mode == 1) m_.decorate(var, Flat);
        if (mode == 4 || mode == 5 || mode == 7) m_.decorate(var, NoPerspective);
        if (mode == 3 || mode == 5) m_.decorate(var, Centroid);
        if (mode == 6 || mode == 7) {
            m_.cap(35);  // SampleRateShading
            m_.decorate(var, Sample);
        }
    }

    bool alpha_red(u32 i) const { return stage_ == Stage::Pixel && i < 8 && key_.alpha_red >> i & 1; }
    Reg& output(u32 i) {
        Reg& r = out_[i];
        if (r.var || r.link) return r;
        T t = stage_ == Stage::Pixel && i < 8 ? T(key_.out[i] == 1 ? U : key_.out[i] == 2 ? I : F) : F;
        r.link_type = t;
        bool linked = r.system.empty() || key_.link_all || stage_ == Stage::Hull;
        if (linked) {
            u32 ty = type(t, 4);
            if (stage_ == Stage::Hull) ty = m_.array(ty, std::max(out_points_, 1u));
            r.link = m_.global(Output, ty);
            if (stage_ == Stage::Pixel && key_.dual_source && i == 1) {
                m_.decorate(r.link, Location, {0});
                m_.decorate(r.link, spv::Index, {1});
            } else {
                m_.decorate(r.link, Location, {i});
                if (stage_ == Stage::Pixel && key_.dual_source && i == 0) m_.decorate(r.link, spv::Index, {0});
            }
            info_.outputs |= 1u << (i & 31);
        }
        if (stage_ == Stage::Hull) return r;
        bool direct = r.system.empty() && t == F && !index_out_ && key_.so.empty() && !alpha_red(i);
        if (direct) {
            r.var = r.link;
            r.storage = Output;
        } else {
            r.var = m_.global(Private, m_.f32(4), stage_ == Stage::Pixel ? 0 : m_.null(m_.f32(4)));
        }
        return r;
    }

    u32 patch_array_ = 0;
    u32 patch_array() {
        if (!patch_array_) patch_array_ = m_.global(Private, m_.array(m_.f32(4), 32));
        return patch_array_;
    }
    u32 patch(u32 i) {
        Reg& r = pc_[i];
        if (!r.var) r.var = m_.global(Private, m_.f32(4));
        return r.var;
    }

    // Puts scalar v (float) into component c of a register variable.
    void put_component(u32 var, u32 c, u32 v) {
        u32 q = m_.op(OpAccessChain, m_.pointer(Private, m_.f32()), {var, m_.cu(c)});
        m_.put(OpStore, {q, v});
    }
    u32 get_component(u32 var, Storage s, u32 c) {
        u32 q = m_.op(OpAccessChain, m_.pointer(s, m_.f32()), {var, m_.cu(c)});
        return m_.op(OpLoad, m_.f32(), {q});
    }

    void load_inputs() {
        if (arrayed_input()) {
            if (in_array_)
                for (auto& [i, r] : in_) {
                    if (!r.link) continue;
                    for (u32 v = 0; v < vertices_; ++v) {
                        u32 x = m_.op(OpLoad, m_.f32(4), {m_.op(OpAccessChain, m_.pointer(Input, m_.f32(4)), {r.link, m_.cu(v)})});
                        m_.put(OpStore, {m_.op(OpAccessChain, m_.pointer(Private, m_.f32(4)), {in_array_, m_.cu(v), m_.cu(i)}), x});
                    }
                }
        }
        for (auto& [i, r] : in_) {
            if (arrayed_input()) break;
            if (r.link && r.var != r.link) {
                u32 v = m_.op(OpLoad, type(T(r.link_type), 4), {r.link});
                m_.put(OpStore, {r.var, as(v, T(r.link_type), F, 4)});
            }
            for (auto& s : r.system) {
                std::vector<u32> parts;  // floats, one for each component of the mask
                auto one = [&](u32 v) { parts.push_back(m_.op(OpBitcast, m_.f32(), {v})); };
                switch (s.name) {
                case N_POSITION: {
                    u32 v = m_.op(OpLoad, m_.f32(4), {builtin(BFragCoord, Input, m_.f32(4))});
                    u32 w = m_.op(OpFDiv, m_.f32(), {m_.cf(1), part(v, 3, F)});
                    v = m_.op(OpCompositeInsert, m_.f32(4), {w, v, 3});
                    m_.put(OpStore, {r.var, v});
                    continue;
                }
                case N_VERTEX_ID:
                case N_INSTANCE_ID: {
                    bool vertex = s.name == N_VERTEX_ID;
                    m_.cap(4427);  // DrawParameters
                    u32 a = m_.op(OpLoad, m_.sint(), {builtin(vertex ? BVertexIndex : BInstanceIndex, Input, m_.sint())});
                    u32 b = m_.op(OpLoad, m_.sint(), {builtin(vertex ? BBaseVertex : BBaseInstance, Input, m_.sint())});
                    one(m_.op(OpISub, m_.sint(), {a, b}));
                    break;
                }
                case N_PRIMITIVE_ID: one(builtin_uint(BPrimitiveId)); break;
                case N_SAMPLE_INDEX:
                    m_.cap(35);
                    one(builtin_uint(BSampleId));
                    break;
                case N_LAYER:
                    m_.cap(2);
                    one(builtin_uint(BLayer));
                    break;
                case N_VIEWPORT:
                    m_.cap(57);  // MultiViewport
                    one(builtin_uint(BViewportIndex));
                    break;
                case N_FRONT_FACE: {
                    u32 f = builtin(BFrontFacing, Input, m_.bool_());
                    one(m_.op(OpSelect, m_.uint(), {m_.op(OpLoad, m_.bool_(), {f}), m_.cu(~0u), m_.cu(0)}));
                    break;
                }
                case N_CLIP:
                case N_CULL: continue;  // the rasterizer has used them
                default: fail("system value " + std::to_string(s.name) + " as an input");
                }
                u32 k = 0;
                for (u32 c = 0; c < 4; ++c)
                    if (s.mask >> c & 1 && k < parts.size()) put_component(r.var, c, parts[k++]);
            }
            if (in_array_) {
                u32 q = m_.op(OpAccessChain, m_.pointer(Private, m_.f32(4)), {in_array_, m_.cu(i)});
                m_.put(OpStore, {q, m_.op(OpLoad, m_.f32(4), {r.var})});
            }
        }
        if (stage_ == Stage::Domain) {
            for (auto& [i, r] : pc_) {
                if (!r.link) continue;
                u32 v = m_.op(OpLoad, m_.f32(4), {r.link});
                m_.put(OpStore, {r.var, v});
                if (index_pc_) m_.put(OpStore, {m_.op(OpAccessChain, m_.pointer(Private, m_.f32(4)), {patch_array(), m_.cu(i)}), v});
            }
        }
        for (auto& [t, var] : special_) {
            u32 b = t == INPUT_THREAD_ID ? BGlobalInvocationId : t == INPUT_THREAD_GROUP_ID ? BWorkgroupId : t == INPUT_THREAD_ID_IN_GROUP ? BLocalInvocationId : BTessCoord;
            u32 v;
            if (b == BTessCoord) v = m_.op(OpLoad, m_.f32(3), {builtin(b, Input, m_.f32(3))});
            else v = m_.op(OpBitcast, m_.f32(3), {m_.op(OpLoad, m_.uint(3), {builtin(b, Input, m_.uint(3))})});
            m_.put(OpStore, {var, m_.op(OpCompositeConstruct, m_.f32(4), {v, m_.cf(0)})});
        }
    }

    // Copies the output registers to where Vulkan looks for them: at the end, or for each vertex emitted.
    std::vector<u32> clip_, cull_;  // variables' sizes are known once all is declared
    void store_outputs() {
        if (stage_ == Stage::Hull) return;
        u32 clip_n = 0, cull_n = 0, clip = 0, cull = 0;
        for (auto& [i, r] : out_)
            for (auto& s : r.system) (s.name == N_CLIP ? clip_n : s.name == N_CULL ? cull_n : clip) += s.name == N_CLIP || s.name == N_CULL ? count(s.mask) : 0;
        clip = 0;
        for (auto& [i, r] : out_) {
            u32 value = 0;
            auto whole = [&] {
                if (value) return value;
                u32 from = r.var;
                Storage st = r.storage;
                if (out_array_) {
                    from = m_.op(OpAccessChain, m_.pointer(Private, m_.f32(4)), {out_array_, m_.cu(i)});
                    st = Private;
                }
                (void)st;
                return value = m_.op(OpLoad, m_.f32(4), {from});
            };
            if (r.link && alpha_red(i)) m_.put(OpStore, {r.link, m_.op(OpVectorShuffle, m_.f32(4), {whole(), value, 3, 3, 3, 3})});
            else if (r.link && (r.link != r.var || out_array_)) m_.put(OpStore, {r.link, as(whole(), F, T(r.link_type), 4)});
            for (auto& s : r.system) {
                switch (s.name) {
                case N_POSITION: m_.put(OpStore, {builtin(BPosition, Output, m_.f32(4)), whole()}); break;
                case N_LAYER:
                case N_VIEWPORT: {
                    if (stage_ != Stage::Geometry) {
                        m_.ext("SPV_EXT_shader_viewport_index_layer");
                        m_.cap(5254);
                    } else {
                        m_.cap(s.name == N_LAYER ? 2 : 57);
                    }
                    u32 v = m_.op(OpBitcast, m_.sint(), {part(whole(), u32(__builtin_ctz(s.mask)), F)});
                    m_.put(OpStore, {builtin(s.name == N_LAYER ? BLayer : BViewportIndex, Output, m_.sint()), v});
                    break;
                }
                case N_CLIP:
                case N_CULL: {
                    bool is_clip = s.name == N_CLIP;
                    m_.cap(is_clip ? 32 : 33);
                    info_.clips = true;
                    u32 var = builtin(is_clip ? BClipDistance : BCullDistance, Output, m_.array(m_.f32(), is_clip ? clip_n : cull_n));
                    u32& at = is_clip ? clip : cull;
                    for (u32 c = 0; c < 4; ++c)
                        if (s.mask >> c & 1) m_.put(OpStore, {m_.op(OpAccessChain, m_.pointer(Output, m_.f32()), {var, m_.cu(at++)}), part(whole(), c, F)});
                    break;
                }
                case N_PRIMITIVE_ID:
                    m_.put(OpStore, {builtin(BPrimitiveId, Output, m_.sint()), m_.op(OpBitcast, m_.sint(), {part(whole(), u32(__builtin_ctz(s.mask)), F)})});
                    break;
                default: break;  // tessellation factors have their own place
                }
            }
            for (auto& [var, so] : so_) {
                if (so.reg != i) continue;
                std::vector<u32> a{whole(), whole()};
                for (u32 c = 0; c < so.count; ++c) a.push_back(so.first + c);
                m_.put(OpStore, {var, so.count == 1 ? part(whole(), so.first, F) : m_.op(OpVectorShuffle, m_.f32(so.count), a)});
            }
        }
    }

    void declare_stream_out() {
        if (key_.so.empty()) return;
        m_.cap(53);  // TransformFeedback
        if (stage_ != Stage::Geometry || true) m_.mode(11);  // Xfb
        u32 at = 16;
        for (auto& s : key_.so) {
            if (s.reg == 0xFF) continue;
            u32 v = m_.global(Output, m_.f32(s.count));
            m_.decorate(v, Location, {at++});
            m_.decorate(v, XfbBuffer, {s.slot});
            m_.decorate(v, XfbStride, {key_.so_stride[s.slot]});
            m_.decorate(v, Offset, {s.offset});
            if (s.stream) m_.decorate(v, Stream, {s.stream});
            so_.push_back({v, s});
        }
    }

    // ---- the entry point ----

    std::vector<u32> entry() {
        static constexpr u32 kModels[] = {4, 0, 3, 1, 2, 5};  // Fragment, Vertex, Geometry, TessellationControl, TessellationEvaluation, GLCompute
        if (stage_ != Stage::Hull && bodies_.empty()) begin(), close_function();
        // Registers that were declared but not used still have a place in the interface.
        if (stage_ != Stage::Geometry || !in_array_) for (auto& [i, r] : in_) input(i);
        for (auto& [i, r] : out_) output(i);
        if (stage_ == Stage::Domain)
            for (auto& [i, r] : pc_) {
                patch(i);
                r.link = m_.global(Input, m_.f32(4));
                m_.decorate(r.link, Location, {31 - i});
                m_.decorate(r.link, Patch);
            }
        u32 fn = m_.id(), v = m_.void_();
        m_.put(OpFunction, {v, fn, 0, m_.type(OpTypeFunction, {v})});
        m_.label(m_.id());
        load_inputs();
        if (stage_ == Stage::Hull) {
            hull_entry();
        } else {
            for (u32 b : bodies_) m_.op(OpFunctionCall, v, {b});
            if (stage_ != Stage::Geometry && stage_ != Stage::Compute) store_outputs();
        }
        m_.put(OpReturn, {});
        m_.put(OpFunctionEnd, {});
        modes();
        return m_.finish(kModels[int(stage_)], fn);
    }

    void hull_entry() {
        u32 v = m_.void_();
        bool control = false;
        for (auto& p : phases_)
            if (p.control) {
                control = true;
                m_.op(OpFunctionCall, v, {p.fn});
            }
        if (!control)  // the control points go through as they are, and the bytecode does not say which registers they have
            for (u32 i = 0; i < 32; ++i) {
                if (!(key_.pass >> i & 1)) continue;
                u32 me = invocation();
                u32 x = m_.op(OpLoad, m_.f32(4), {m_.op(OpAccessChain, m_.pointer(Input, m_.f32(4)), {input(i).link, me})});
                m_.put(OpStore, {m_.op(OpAccessChain, m_.pointer(Output, m_.f32(4)), {output(i).link, me}), x});
            }
        m_.put(OpControlBarrier, {m_.cu(2), m_.cu(4), m_.cu(0)});
        u32 first = m_.id(), end = m_.id();
        u32 c = m_.op(OpIEqual, m_.bool_(), {invocation(), m_.cu(0)});
        m_.put(OpSelectionMerge, {end, 0});
        m_.put(OpBranchConditional, {c, first, end});
        m_.label(first);
        for (auto& p : phases_) {
            if (p.control) continue;
            for (u32 i = 0; i < p.instances; ++i) {
                m_.put(OpStore, {instance(), m_.cu(i)});
                m_.op(OpFunctionCall, v, {p.fn});
            }
        }
        u32 outer = 0, inner = 0;
        for (auto& [i, r] : pc_) {
            u32 var = patch(i);
            u32 from = index_pc_ ? m_.op(OpAccessChain, m_.pointer(Private, m_.f32(4)), {patch_array(), m_.cu(i)}) : var;
            u32 x = m_.op(OpLoad, m_.f32(4), {from});
            u32 link = m_.global(Output, m_.f32(4));
            m_.decorate(link, Location, {31 - i});
            m_.decorate(link, Patch);
            m_.put(OpStore, {link, x});
            for (auto& s : r.system) {
                u32 slot, b = BTessLevelOuter;
                switch (s.name) {
                case N_QUAD_U0: case N_QUAD_V0: case N_QUAD_U1: case N_QUAD_V1: slot = s.name - N_QUAD_U0; break;
                case N_TRI_U: case N_TRI_V: case N_TRI_W: slot = s.name - N_TRI_U; break;
                case N_LINE_DENSITY: slot = 0; break;
                case N_LINE_DETAIL: slot = 1; break;
                case N_QUAD_IN_U: case N_TRI_IN: slot = 0; b = BTessLevelInner; break;
                case N_QUAD_IN_V: slot = 1; b = BTessLevelInner; break;
                default: continue;
                }
                u32& lv = b == BTessLevelOuter ? outer : inner;
                if (!lv) {
                    lv = builtin(b, Output, m_.array(m_.f32(), b == BTessLevelOuter ? 4 : 2));
                    m_.decorate(lv, Patch);
                }
                m_.put(OpStore, {m_.op(OpAccessChain, m_.pointer(Output, m_.f32()), {lv, m_.cu(slot)}), part(x, u32(__builtin_ctz(s.mask)), F)});
            }
        }
        m_.put(OpBranch, {end});
        m_.label(end);
    }

    void modes() {
        switch (stage_) {
        case Stage::Pixel:
            m_.mode(7);  // OriginUpperLeft
            if (early_z_) m_.mode(9);
            if (depth_) m_.mode(12);
            break;
        case Stage::Compute: m_.mode(17, {info_.group[0], info_.group[1], info_.group[2]}); break;
        case Stage::Geometry: {
            m_.cap(2);
            u32 in = gs_in_ == 1 ? 19 : gs_in_ == 2 ? 20 : gs_in_ == 3 ? 22 : gs_in_ == 6 ? 21 : 23;
            m_.mode(in);
            m_.mode(gs_out_ == 1 ? 27 : gs_out_ == 3 ? 28 : 29);
            m_.mode(26, {std::max(gs_max_, 1u)});
            m_.mode(0, {gs_instances_});
            break;
        }
        case Stage::Hull:
            m_.cap(3);
            m_.mode(26, {std::max(out_points_, 1u)});
            break;
        case Stage::Domain: m_.cap(3); m_.mode(tess_domain_ == 1 ? 25 : tess_domain_ == 2 ? 22 : 24); break;
        default: break;
        }
        // Partitioning, winding and output primitive belong to the hull shader in Direct3D; Vulkan takes them from either stage.
        if (stage_ == Stage::Hull) {
            m_.mode(tess_part_ == 3 ? 2 : tess_part_ == 4 ? 3 : 1);
            m_.mode(tess_out_ == 3 ? 4 : 5);  // clockwise triangles: with y down it is the same winding
            if (tess_out_ == 1) m_.mode(10);
            info_.control_points = out_points_;
        }
    }

    // ---- declarations ----

    void slot(Kind k, Dim d, u32 i, u32 base, u32 var, T t = F) {
        m_.decorate(var, DescriptorSet, {set_});
        m_.decorate(var, Binding, {base + i});
        info_.slots.push_back({k, d, u8(i), base + i, t});
    }

    u32 image_type(Dim d, T t, bool storage, u32 format) {
        static constexpr u8 kDims[] = {1, 5, 0, 1, 1, 2, 3, 0, 1, 1, 3};
        bool array = d == Tex1DArray || d == Tex2DArray || d == Tex2DMSArray || d == CubeArray, ms = d == Tex2DMS || d == Tex2DMSArray;
        if (d == Buffer) m_.cap(storage ? 47 : 46);
        if (d == Tex1D || d == Tex1DArray) m_.cap(storage ? 44 : 43);
        if (d == CubeArray) m_.cap(storage ? 34 : 45);
        return m_.type(OpTypeImage, {type(t, 1), kDims[d], 0, array, ms, storage ? 2u : 1u, format});
    }

    T return_type(u32 token) {
        u32 r = token & 0xF;
        return r == 3 ? I : r == 4 ? U : F;
    }

    u32 words_block(bool read_only) {  // struct { uint a[]; }
        u32 a = m_.own_type(OpTypeRuntimeArray, {m_.uint()});
        m_.decorate(a, ArrayStride, {4});
        u32 s = m_.own_type(OpTypeStruct, {a});
        m_.decorate(s, Block);
        m_.decorate_member(s, 0, Offset, {0});
        if (read_only) m_.decorate_member(s, 0, NonWritable);
        return s;
    }

    void declare(u32 op, u32 token) {
        switch (op) {
        case DCL_TEMPS:
            temps_n_ = code_[at_];
            if (calls_ && temps_.empty()) {
                temps_.assign(temps_n_, 0);
                for (u32& t : temps_) t = m_.global(Private, m_.f32(4));
            }
            break;
        case DCL_INDEXABLE_TEMP: {
            IndexTemp& x = x_[code_[at_]];
            x.size = std::max(1u, code_[at_ + 1]);
            if (calls_) x.var = m_.global(Private, m_.array(m_.f32(4), x.size));
            break;
        }
        case DCL_GLOBAL_FLAGS: early_z_ = token >> 13 & 1; break;
        case DCL_CONSTANT_BUFFER: {
            Operand o = operand();
            u32 i = o.idx[0].imm, n = o.idx[1].imm;
            if (!n) n = 4096;
            u32 a = m_.own_type(OpTypeArray, {m_.f32(4), m_.cu(n)});
            m_.decorate(a, ArrayStride, {16});
            u32 s = m_.own_type(OpTypeStruct, {a});
            m_.decorate(s, Block);
            m_.decorate_member(s, 0, Offset, {0});
            u32 v = m_.global(Uniform, s);
            slot(Kind::Constants, Buffer, i, kConstants, v);
            cbs_[i] = v;
            break;
        }
        case DCL_SAMPLER: {
            Operand o = operand();
            u32 i = o.idx[0].imm, v = m_.global(UniformConstant, m_.type(OpTypeSampler, {}));
            slot(Kind::Sampler, Unknown, i, kSamplers, v);
            samplers_[i] = v;
            break;
        }
        case DCL_RESOURCE: {
            Dim d = Dim(token >> 11 & 0x1F);
            Operand o = operand();
            u32 i = o.idx[0].imm;
            Resource r;
            r.dim = d;
            r.t = return_type(code_[at_]);
            if (d == Buffer && i < 16 && key_.large[i]) {
                r.kind = Kind::RawBuffer;
                r.large = key_.large[i];
                r.var = m_.global(StorageBuffer, words_block(true));
                slot(r.kind, d, i, kResources, r.var);
                srvs_[i] = r;
                break;
            }
            r.kind = d == Buffer ? Kind::TypedBuffer : Kind::Texture;
            r.image = image_type(d, r.t, false, 0);
            r.var = m_.global(UniformConstant, r.image);
            slot(r.kind, d, i, kResources, r.var, r.t);
            srvs_[i] = r;
            break;
        }
        case DCL_RESOURCE_RAW:
        case DCL_RESOURCE_STRUCTURED: {
            Operand o = operand();
            u32 i = o.idx[0].imm;
            Resource r;
            r.kind = Kind::RawBuffer;
            r.t = U;
            r.stride = op == DCL_RESOURCE_STRUCTURED ? code_[at_] : 0;
            r.var = m_.global(StorageBuffer, words_block(true));
            slot(r.kind, Buffer, i, kResources, r.var);
            srvs_[i] = r;
            break;
        }
        case DCL_UAV_TYPED: {
            Dim d = Dim(token >> 11 & 0x1F);
            Operand o = operand();
            u32 i = o.idx[0].imm;
            Resource r;
            r.dim = d;
            r.t = return_type(code_[at_]);
            r.kind = d == Buffer ? Kind::ImageBuffer : Kind::Image;
            u32 format = 0;
            if (uav_use_[i]) format = r.t == F ? 3 : r.t == I ? 24 : 33;  // R32f, R32i, R32ui: only those can be read
            else m_.cap(56);                                              // StorageImageWriteWithoutFormat
            r.image = image_type(d, r.t, true, format);
            r.var = m_.global(UniformConstant, r.image);
            if (token >> 16 & 1) m_.decorate(r.var, Coherent);
            slot(r.kind, d, i, kUavs, r.var, r.t);
            uavs_[i] = r;
            break;
        }
        case DCL_UAV_RAW:
        case DCL_UAV_STRUCTURED: {
            Operand o = operand();
            u32 i = o.idx[0].imm;
            Resource r;
            r.kind = Kind::RwBuffer;
            r.t = U;
            r.stride = op == DCL_UAV_STRUCTURED ? code_[at_] : 0;
            r.var = m_.global(StorageBuffer, words_block(false));
            if (token >> 16 & 1) m_.decorate(r.var, Coherent);
            slot(r.kind, Buffer, i, kUavs, r.var);
            if (uav_use_[i] & 4) {
                r.counter = m_.global(StorageBuffer, words_block(false));
                slot(Kind::Counter, Buffer, i, kCounters, r.counter);
            }
            uavs_[i] = r;
            break;
        }
        case DCL_TGSM_RAW:
        case DCL_TGSM_STRUCTURED: {
            Operand o = operand();
            Resource r;
            r.t = U;
            r.stride = op == DCL_TGSM_STRUCTURED ? code_[at_] : 0;
            u32 bytes = r.stride ? r.stride * code_[at_ + 1] : code_[at_];
            r.var = m_.global(Workgroup, m_.array(m_.uint(), std::max(1u, bytes / 4)));
            groups_[o.idx[0].imm] = r;
            break;
        }
        case DCL_THREAD_GROUP:
            for (int i = 0; i < 3; ++i) info_.group[i] = code_[at_ + i];
            break;
        case DCL_INPUT:
        case DCL_INPUT_SGV:
        case DCL_INPUT_SIV:
        case DCL_INPUT_PS:
        case DCL_INPUT_PS_SGV:
        case DCL_INPUT_PS_SIV: declare_input(op, token); break;
        case DCL_OUTPUT:
        case DCL_OUTPUT_SGV:
        case DCL_OUTPUT_SIV: declare_output(op); break;
        case DCL_GS_INPUT: {
            u32 p = token >> 11 & 0x3F;
            gs_in_ = p;
            vertices_ = p == 6 ? 4 : p == 7 ? 6 : p;
            info_.gs_input = vertices_;
            make_input_array();
            break;
        }
        case DCL_GS_OUTPUT_TOPOLOGY: gs_out_ = token >> 11 & 0x7F; break;
        case DCL_MAX_VERTICES: gs_max_ = code_[at_]; break;
        case DCL_GS_INSTANCES: gs_instances_ = std::max(1u, code_[at_]); break;
        case DCL_INPUT_CONTROL_POINTS:
            vertices_ = token >> 11 & 0x3F;
            if (stage_ == Stage::Hull && key_.patch) vertices_ = key_.patch;
            make_input_array();
            break;
        case DCL_OUTPUT_CONTROL_POINTS: out_points_ = token >> 11 & 0x3F; break;
        case DCL_TESS_DOMAIN: tess_domain_ = token >> 11 & 3; break;
        case DCL_TESS_PARTITIONING: tess_part_ = token >> 11 & 7; break;
        case DCL_TESS_OUTPUT_PRIMITIVE: tess_out_ = token >> 11 & 7; break;
        case DCL_HS_FORK_INSTANCES:
        case DCL_HS_JOIN_INSTANCES: phase_instances_ = code_[at_]; break;
        case DCL_INDEX_RANGE:
        case DCL_HS_MAX_TESSFACTOR:
        case DCL_STREAM: break;
        case DCL_FUNCTION_BODY:
        case DCL_FUNCTION_TABLE:
        case DCL_INTERFACE: fail("shader interfaces");
        }
    }

    void make_input_array() {
        if (index_in_ && !in_array_) in_array_ = m_.global(Private, m_.array(m_.array(m_.f32(4), 32), std::max(vertices_, 1u)));
    }

    void declare_input(u32 op, u32 token) {
        Operand o = operand();
        switch (o.type) {
        case INPUT:
        case INPUT_CONTROL_POINT: {
            u32 i = o.dims == 2 ? o.idx[1].imm : o.idx[0].imm;
            if (i >= 32) fail("an input register over 31");
            Reg& r = in_[i];
            if (op == DCL_INPUT_PS || op == DCL_INPUT_PS_SIV || op == DCL_INPUT_PS_SGV) r.mode = token >> 11 & 0xF;
            if (op != DCL_INPUT && op != DCL_INPUT_PS) {
                u32 name = code_[at_] & 0xFFFF;
                if (!arrayed_input()) r.system.push_back({name, o.mask});
                if (stage_ == Stage::Vertex && name != N_VERTEX_ID && name != N_INSTANCE_ID) r.system.pop_back();
            }
            if (index_in_ && !arrayed_input() && !in_array_) in_array_ = m_.global(Private, m_.array(m_.f32(4), 32));
            break;
        }
        case INPUT_PATCH_CONSTANT: pc_[o.idx[0].imm]; break;
        case INPUT_DOMAIN_POINT:
        case INPUT_THREAD_ID:
        case INPUT_THREAD_GROUP_ID:
        case INPUT_THREAD_ID_IN_GROUP:
            if (!special_[o.type]) special_[o.type] = m_.global(Private, m_.f32(4));
            break;
        default: break;
        }
    }

    void declare_output(u32 op) {
        Operand o = operand();
        switch (o.type) {
        case OUTPUT: {
            u32 i = o.idx[0].imm;
            if (i >= 32) fail("an output register over 31");
            bool pc = stage_ == Stage::Hull && phase_ != HS_CONTROL_POINT_PHASE;
            Reg& r = (pc ? pc_ : out_)[i];
            if (op != DCL_OUTPUT) r.system.push_back({code_[at_] & 0xFFFF, o.mask});
            if (!pc && index_out_ && !out_array_ && stage_ != Stage::Hull) out_array_ = m_.global(Private, m_.array(m_.f32(4), 32));
            break;
        }
        case OUTPUT_DEPTH:
        case OUTPUT_DEPTH_GREATER_EQUAL:
        case OUTPUT_DEPTH_LESS_EQUAL:
            depth_ = builtin(BFragDepth, Output, m_.f32());
            info_.writes_depth = true;
            if (o.type != OUTPUT_DEPTH) m_.mode(o.type == OUTPUT_DEPTH_GREATER_EQUAL ? 14 : 15);
            break;
        case OUTPUT_COVERAGE_MASK: mask_ = builtin(BSampleMask, Output, m_.array(m_.sint(), 1)); break;
        }
    }

    void custom_data() {
        u32 kind = code_[at_] >> 11, words = code_[at_ + 1];
        if (kind != 3 || words <= 2) return;  // only the immediate constant buffer matters
        std::vector<u32> rows;
        for (u32 i = 2; i + 3 < words; i += 4) {
            std::vector<u32> c;
            for (u32 k = 0; k < 4; ++k) c.push_back(float_bits(code_[at_ + i + k]));
            rows.push_back(m_.constant(m_.f32(4), c));
        }
        u32 t = m_.array(m_.f32(4), u32(rows.size()));
        icb_ = m_.global(Private, t, m_.constant(t, rows));
    }

    // ---- instructions ----

    void instruction() {
        u32 start = at_, token = code_[at_], op = opcode(token), next = at_ + length(at_);
        if (op == CUSTOMDATA) {
            custom_data();
            at_ = next;
            return;
        }
        ++at_;
        int off[3] = {0, 0, 0};
        for (u32 e = token; e >> 31;) {
            e = code_[at_++];
            if ((e & 0x3F) == 1)
                for (int i = 0; i < 3; ++i) off[i] = int32_t(e << (19 - 4 * i)) >> 28;  // three signed 4-bit offsets at bit 9
        }
        bool sat = token >> 13 & 1;
        if ((op >= DCL_RESOURCE && op <= DCL_GLOBAL_FLAGS) || (op >= DCL_STREAM && op <= DCL_RESOURCE_STRUCTURED) || op == DCL_GS_INSTANCES) {
            declare(op, token);
        } else if (op == HS_DECLS) {
        } else if (op == HS_CONTROL_POINT_PHASE || op == HS_FORK_PHASE || op == HS_JOIN_PHASE) {
            close_function();
            phase_ = op;
            phase_instances_ = 1;
            temps_n_ = 0;
            x_.clear();
        } else if (op == LABEL) {
            close_function();
            Operand o = operand();
            u32& fn = labels_[o.idx[0].imm];
            if (!fn) fn = m_.id();
            start_function(fn);
        } else {
            // These end the block before them, if it has not ended by itself.
            bool ends = op == CASE || op == DEFAULT || op == ELSE || op == ENDIF || op == ENDLOOP || op == ENDSWITCH;
            if (!ends) begin();
            if (!flow(op, token) && !texture(op, token, off) && !memory(op, token)) arithmetic(op, token, sat);
        }
        (void)start;
        at_ = next;
    }

    u32 test(u32 token) {
        Operand o = operand();
        return m_.op(token >> 18 & 1 ? OpINotEqual : OpIEqual, m_.bool_(), {scalar(o, U), m_.cu(0)});
    }
    void conditional(u32 cond, u32 target_id, void (Translator::*action)(u32)) {
        u32 yes = m_.id(), no = m_.id();
        m_.put(OpSelectionMerge, {no, 0});
        m_.put(OpBranchConditional, {cond, yes, no});
        label(yes);
        (this->*action)(target_id);
        label(no);
    }
    void leave(u32) {
        m_.put(OpReturn, {});
        open_ = false;
    }
    void jump(u32 to) { branch(to); }
    u32 break_target() {
        for (size_t i = blocks_.size(); i--;)
            if (blocks_[i].kind != Nest::If) return blocks_[i].merge;
        fail("a break outside a loop");
    }
    u32 continue_target() {
        for (size_t i = blocks_.size(); i--;)
            if (blocks_[i].kind == Nest::Loop) return blocks_[i].other;
        fail("a continue outside a loop");
    }

    bool flow(u32 op, u32 token) {
        switch (op) {
        case NOP: return true;
        case IF: {
            u32 c = test(token);
            Nest b;
            b.kind = Nest::If;
            b.merge = m_.id();
            b.other = m_.id();
            u32 then = m_.id();
            m_.put(OpSelectionMerge, {b.merge, 0});
            m_.put(OpBranchConditional, {c, then, b.other});
            label(then);
            blocks_.push_back(b);
            return true;
        }
        case ELSE:
            branch(blocks_.back().merge);
            label(blocks_.back().other);
            blocks_.back().has_else = true;
            return true;
        case ENDIF: {
            Nest b = blocks_.back();
            blocks_.pop_back();
            branch(b.merge);
            if (!b.has_else) {
                label(b.other);
                branch(b.merge);
            }
            label(b.merge);
            return true;
        }
        case LOOP: {
            Nest b;
            b.kind = Nest::Loop;
            b.header = m_.id();
            b.merge = m_.id();
            b.other = m_.id();
            branch(b.header);
            label(b.header);
            m_.put(OpLoopMerge, {b.merge, b.other, 0});
            u32 body = m_.id();
            branch(body);
            label(body);
            blocks_.push_back(b);
            return true;
        }
        case ENDLOOP: {
            Nest b = blocks_.back();
            blocks_.pop_back();
            branch(b.other);
            label(b.other);
            branch(b.header);
            label(b.merge);
            return true;
        }
        case BREAK: branch(break_target()); return true;
        case BREAKC: conditional(test(token), break_target(), &Translator::jump); return true;
        case CONTINUE: branch(continue_target()); return true;
        case CONTINUEC: conditional(test(token), continue_target(), &Translator::jump); return true;
        case SWITCH: {
            Operand o = operand();
            Nest b;
            b.kind = Nest::Switch;
            b.selector = scalar(o, U);
            b.merge = m_.id();
            b.patch = m_.code_size();
            blocks_.push_back(b);
            open_ = false;
            return true;
        }
        case CASE:
        case DEFAULT: {
            Nest& b = blocks_.back();
            u32 l;
            if (b.last_label && b.last_case == m_.code_size()) {
                l = b.last_label;
            } else {
                l = m_.id();
                branch(l);
                label(l);
            }
            b.last_label = l;
            b.last_case = m_.code_size();
            if (op == DEFAULT) b.def = l;
            else {
                Operand o = operand();
                b.cases.push_back({o.imm[0], l});
            }
            return true;
        }
        case ENDSWITCH: {
            Nest b = blocks_.back();
            blocks_.pop_back();
            branch(b.merge);
            m_.insert_switch(b.patch, b.selector, b.merge, b.def ? b.def : b.merge, b.cases);
            label(b.merge);
            return true;
        }
        case RET: leave(0); return true;
        case RETC: conditional(test(token), 0, &Translator::leave); return true;
        case CALL:
        case CALLC: {
            u32 c = op == CALLC ? test(token) : 0;
            Operand o = operand();
            u32& fn = labels_[o.idx[0].imm];
            if (!fn) fn = m_.id();
            u32 no = m_.id();
            if (c) {
                u32 yes = m_.id();
                m_.put(OpSelectionMerge, {no, 0});
                m_.put(OpBranchConditional, {c, yes, no});
                label(yes);
            }
            m_.op(OpFunctionCall, m_.void_(), {fn});
            if (c) {
                branch(no);
                label(no);
            }
            return true;
        }
        case DISCARD: {
            info_.has_discard = true;
            m_.ext("SPV_EXT_demote_to_helper_invocation");
            m_.cap(5379);
            u32 c = test(token), yes = m_.id(), no = m_.id();
            m_.put(OpSelectionMerge, {no, 0});
            m_.put(OpBranchConditional, {c, yes, no});
            label(yes);
            m_.put(OpDemoteToHelperInvocation, {});
            branch(no);
            label(no);
            return true;
        }
        case EMIT: store_outputs(); m_.put(OpEmitVertex, {}); return true;
        case CUT: m_.put(OpEndPrimitive, {}); return true;
        case EMITTHENCUT: store_outputs(); m_.put(OpEmitVertex, {}); m_.put(OpEndPrimitive, {}); return true;
        case EMIT_STREAM:
        case CUT_STREAM:
        case EMITTHENCUT_STREAM: {
            u32 s = operand().idx[0].imm;
            if (op != CUT_STREAM) store_outputs();
            if (s) m_.cap(54);  // GeometryStreams
            if (op != CUT_STREAM) s ? m_.put(OpEmitStreamVertex, {m_.cu(s)}) : m_.put(OpEmitVertex, {});
            if (op != EMIT_STREAM) s ? m_.put(OpEndStreamPrimitive, {m_.cu(s)}) : m_.put(OpEndPrimitive, {});
            return true;
        }
        case SYNC: {
            u32 f = token >> 11 & 0xF;  // 1 threads, 2 group memory, 4 UAVs of the group, 8 UAVs
            u32 what = 8 | (f & 2 ? 0x100 : 0) | (f & 0xC ? 0x40 | 0x800 : 0), scope = f & 8 ? 1 : 2;
            if (stage_ != Stage::Compute) f &= ~1u, scope = 1;
            if (f & 1) m_.put(OpControlBarrier, {m_.cu(2), m_.cu(scope), m_.cu(what)});
            else m_.put(OpMemoryBarrier, {m_.cu(scope), m_.cu(what)});
            return true;
        }
        }
        return false;
    }

    // ---- textures ----

    static u32 coords(Dim d) {
        static constexpr u8 n[] = {0, 1, 1, 2, 2, 3, 3, 2, 3, 3, 4};
        return n[d];
    }
    static u32 spatial(Dim d) {
        static constexpr u8 n[] = {0, 1, 1, 2, 2, 3, 3, 1, 2, 2, 3};
        return n[d];
    }
    static u32 low(u32 n) { return (1u << n) - 1; }

    Resource& resource(const Operand& o) {
        auto& set = o.type == UNORDERED_ACCESS_VIEW ? uavs_ : o.type == THREAD_GROUP_SHARED_MEMORY ? groups_ : srvs_;
        auto it = set.find(o.idx[0].imm);
        if (it == set.end()) fail("a resource that was not declared");
        return it->second;
    }
    u32 image(const Resource& r) { return m_.op(OpLoad, r.image, {r.var}); }

    bool texture(u32 op, u32 token, const int* off) {
        bool offsets = off[0] || off[1] || off[2];
        auto offset_constant = [&](Dim d) {
            int n = int(spatial(d));
            std::vector<u32> p;
            for (int i = 0; i < n; ++i) p.push_back(m_.ci(off[i]));
            return n == 1 ? p[0] : m_.constant(m_.sint(n), p);
        };
        switch (op) {
        case SAMPLE: case SAMPLE_B: case SAMPLE_L: case SAMPLE_D: case SAMPLE_C: case SAMPLE_C_LZ: {
            Operand to = operand(), at = operand(), res = operand(), smp = operand();
            Resource& r = resource(res);
            u32 si = m_.op(OpSampledImage, m_.type(OpTypeSampledImage, {r.image}), {image(r), m_.op(OpLoad, m_.type(OpTypeSampler, {}), {samplers_[smp.idx[0].imm]})});
            u32 xy = src(at, low(coords(r.dim)), F), t4 = type(r.t, 4);
            std::vector<u32> a{si, xy}, more;
            u32 bits = 0;
            bool lod = false;
            if (op == SAMPLE_C || op == SAMPLE_C_LZ) a.push_back(scalar(operand(), F));
            if (op == SAMPLE_B) bits |= 1, more.push_back(scalar(operand(), F));
            if (op == SAMPLE_L) bits |= 2, lod = true, more.push_back(scalar(operand(), F));
            if (op == SAMPLE_C_LZ) bits |= 2, lod = true, more.push_back(m_.cf(0));
            if (op == SAMPLE_D) {
                bits |= 4;
                lod = true;
                more.push_back(src(operand(), low(spatial(r.dim)), F));
                more.push_back(src(operand(), low(spatial(r.dim)), F));
            }
            if (!lod && stage_ != Stage::Pixel) bits = 2, lod = true, more = {m_.cf(0)};
            if (offsets && r.dim != Cube && r.dim != CubeArray) bits |= 8, more.push_back(offset_constant(r.dim));
            if (bits) a.push_back(bits), a.insert(a.end(), more.begin(), more.end());
            if (op == SAMPLE_C || op == SAMPLE_C_LZ) {
                u32 v = m_.op(lod ? OpImageSampleDrefExplicitLod : OpImageSampleDrefImplicitLod, m_.f32(), a);
                int n = count(to.mask);
                store(to, n == 1 ? v : m_.op(OpCompositeConstruct, m_.f32(n), std::vector<u32>(n, v)), F);
            } else {
                store4(to, res, m_.op(lod ? OpImageSampleExplicitLod : OpImageSampleImplicitLod, t4, a), r.t);
            }
            return true;
        }
        case GATHER4: case GATHER4_C: case GATHER4_PO: case GATHER4_PO_C: {
            Operand to = operand(), at = operand(), po;
            bool programmed = op == GATHER4_PO || op == GATHER4_PO_C;
            if (programmed) po = operand();
            Operand res = operand(), smp = operand();
            Resource& r = resource(res);
            bool compare = op == GATHER4_C || op == GATHER4_PO_C;
            u32 si = m_.op(OpSampledImage, m_.type(OpTypeSampledImage, {r.image}), {image(r), m_.op(OpLoad, m_.type(OpTypeSampler, {}), {samplers_[smp.idx[0].imm]})});
            std::vector<u32> a{si, src(at, low(coords(r.dim)), F)};
            a.push_back(compare ? scalar(operand(), F) : m_.cu(smp.swizzle[0]));
            if (programmed) {
                m_.cap(25);  // ImageGatherExtended
                a.push_back(16);
                a.push_back(src(po, 3, I));
            } else if (offsets) {
                a.push_back(8);
                a.push_back(offset_constant(r.dim));
            }
            store4(to, res, m_.op(compare ? OpImageDrefGather : OpImageGather, type(r.t, 4), a), r.t);
            return true;
        }
        case LD: case LD_MS: {
            Operand to = operand(), at = operand(), res = operand();
            Resource& r = resource(res);
            if (r.large) {
                u32 element = scalar(at, U);
                if (offsets) element = m_.op(OpIAdd, m_.uint(), {element, m_.cu(u32(off[0]))});
                store4(to, res, from_words(res, r, element), r.t);
                return true;
            }
            std::vector<u32> a{image(r)};
            u32 xy = src(at, low(coords(r.dim)), I);
            if (offsets) {  // added here: a constant offset is not allowed with every image
                int n = int(coords(r.dim)), s = int(spatial(r.dim));
                std::vector<u32> p;
                for (int i = 0; i < n; ++i) p.push_back(m_.ci(i < s ? off[i] : 0));
                xy = m_.op(OpIAdd, m_.sint(n), {xy, n == 1 ? p[0] : m_.constant(m_.sint(n), p)});
            }
            a.push_back(xy);
            if (op == LD_MS) a.push_back(64), a.push_back(scalar(operand(), I));
            else if (r.dim != Buffer) a.push_back(2), a.push_back(src(at, 8, I));
            store4(to, res, m_.op(OpImageFetch, type(r.t, 4), a), r.t);
            return true;
        }
        case LD_UAV_TYPED: {
            Operand to = operand(), at = operand(), res = operand();
            Resource& r = resource(res);
            store4(to, res, m_.op(OpImageRead, type(r.t, 4), {image(r), src(at, low(coords(r.dim)), I)}), r.t);
            return true;
        }
        case STORE_UAV_TYPED: {
            Operand res = operand(), at = operand(), v = operand();
            Resource& r = resource(res);
            const u32 slot = res.idx[0].imm;
            const u32 where = src(at, low(coords(r.dim)), I);
            u32 value = src(v, 0xF, r.t);
            if (r.t == F && slot < 64 && key_.alpha_uavs >> slot & 1) value = m_.op(OpVectorShuffle, m_.f32(4), {value, value, 3, 3, 3, 3});
            m_.put(OpImageWrite, {image(r), where, value});
            return true;
        }
        case RESINFO: {
            Operand to = operand(), level = operand(), res = operand();
            Resource& r = resource(res);
            m_.cap(50);  // ImageQuery
            u32 kind = token >> 11 & 3;  // 0 float, 1 reciprocal, 2 integer
            bool storage = res.type == UNORDERED_ACCESS_VIEW, ms = r.dim == Tex2DMS || r.dim == Tex2DMSArray;
            int n = int(r.dim == Cube ? 2 : r.dim == CubeArray ? 3 : coords(r.dim));
            u32 img = image(r);
            u32 lv = src(level, 1, I);
            u32 size = storage || ms ? m_.op(OpImageQuerySize, m_.sint(n), {img}) : m_.op(OpImageQuerySizeLod, m_.sint(n), {img, lv});
            u32 levels = storage || ms ? m_.ci(1) : m_.op(OpImageQueryLevels, m_.sint(), {img});
            std::vector<u32> p;
            for (int i = 0; i < 3; ++i) {
                u32 v = i < n ? (n == 1 ? size : part(size, u32(i), I)) : m_.ci(0);
                if (r.dim == CubeArray && i == 2) v = m_.op(OpBitcast, m_.sint(), {m_.op(OpUDiv, m_.uint(), {m_.op(OpBitcast, m_.uint(), {v}), m_.cu(1)})});
                bool layer = u32(i) >= spatial(r.dim == Cube || r.dim == CubeArray ? Tex2D : r.dim);
                if (kind != 2) {
                    v = m_.op(OpConvertSToF, m_.f32(), {v});
                    if (kind == 1 && !layer) v = m_.op(OpFDiv, m_.f32(), {m_.cf(1), v});
                }
                p.push_back(v);
            }
            p.push_back(kind == 2 ? levels : m_.op(OpConvertSToF, m_.f32(), {levels}));
            T t = kind == 2 ? I : F;
            store4(to, res, vec(p, t), t);
            return true;
        }
        case BUFINFO: {
            Operand to = operand(), res = operand();
            Resource& r = resource(res);
            u32 v;
            if (r.kind == Kind::TypedBuffer || r.kind == Kind::ImageBuffer) {
                m_.cap(50);
                v = m_.op(OpBitcast, m_.uint(), {m_.op(OpImageQuerySize, m_.sint(), {image(r)})});
            } else {
                v = m_.op(OpArrayLength, m_.uint(), {r.var, 0});
                if (r.large) v = elements(r, v);
                else v = r.stride ? m_.op(OpUDiv, m_.uint(), {v, m_.cu(r.stride / 4)}) : m_.op(OpIMul, m_.uint(), {v, m_.cu(4)});
            }
            int n = count(to.mask);
            store(to, n == 1 ? v : m_.op(OpCompositeConstruct, m_.uint(n), std::vector<u32>(n, v)), U);
            return true;
        }
        case SAMPLE_INFO: {
            Operand to = operand(), res = operand();
            u32 n = m_.ci(1);
            if (res.type == RESOURCE) {
                m_.cap(50);
                n = m_.op(OpImageQuerySamples, m_.sint(), {image(resource(res))});
            }
            bool integer = token >> 11 & 3;
            u32 v = integer ? m_.op(OpBitcast, m_.f32(), {n}) : m_.op(OpConvertSToF, m_.f32(), {n});
            store4(to, res, vec({v, m_.cf(0), m_.cf(0), m_.cf(0)}, F), F);
            return true;
        }
        case SAMPLE_POS: {
            Operand to = operand(), res = operand(), which = operand();
            store4(to, res, sample_position(res.type == RESOURCE ? m_.op(OpImageQuerySamples, m_.sint(), {image(resource(res))}) : m_.ci(1), scalar(which, U)), F);
            return true;
        }
        case LOD: {
            Operand to = operand(), at = operand(), res = operand(), smp = operand();
            Resource& r = resource(res);
            m_.cap(50);
            u32 si = m_.op(OpSampledImage, m_.type(OpTypeSampledImage, {r.image}), {image(r), m_.op(OpLoad, m_.type(OpTypeSampler, {}), {samplers_[smp.idx[0].imm]})});
            u32 v = m_.op(OpImageQueryLod, m_.f32(2), {si, src(at, low(spatial(r.dim)), F)});
            store4(to, res, vec({part(v, 0, F), part(v, 1, F), m_.cf(0), m_.cf(0)}, F), F);
            return true;
        }
        }
        return false;
    }

    // The standard sample pattern, from a table of 1, 2, 4 and 8 samples.
    u32 pattern_ = 0;
    u32 sample_position(u32 samples, u32 which) {
        m_.cap(50);
        if (!pattern_) {
            static constexpr float k[] = {0, 0, .25f, .25f, -.25f, -.25f, -.125f, -.375f, .375f, -.125f, -.375f, .125f, .125f, .375f,
                                          .0625f, -.1875f, -.0625f, .1875f, .3125f, .0625f, -.1875f, -.3125f, -.3125f, .3125f, -.4375f, -.0625f, .1875f, .4375f, .4375f, -.4375f, 0, 0};
            std::vector<u32> rows;
            for (int i = 0; i < 16; ++i) rows.push_back(m_.constant(m_.f32(4), {m_.cf(k[2 * i]), m_.cf(k[2 * i + 1]), m_.cf(0), m_.cf(0)}));
            u32 t = m_.array(m_.f32(4), 16);
            pattern_ = m_.global(Private, t, m_.constant(t, rows));
        }
        u32 at = m_.op(OpIAdd, m_.uint(), {m_.op(OpISub, m_.uint(), {m_.op(OpBitcast, m_.uint(), {samples}), m_.cu(1)}), which});
        return m_.op(OpLoad, m_.f32(4), {m_.op(OpAccessChain, m_.pointer(Private, m_.f32(4)), {pattern_, m_.op(OpBitwiseAnd, m_.uint(), {at, m_.cu(15)})})});
    }

    // ---- buffers ----

    // The address, in words, of byte `offset` of element `element`.
    u32 word(const Resource& r, u32 element, u32 offset) {
        u32 v = offset;
        if (r.stride) v = m_.op(OpIAdd, m_.uint(), {m_.op(OpIMul, m_.uint(), {element, m_.cu(r.stride)}), offset});
        return m_.op(OpShiftRightLogical, m_.uint(), {v, m_.cu(2)});
    }
    u32 word_pointer(const Operand& res, const Resource& r, u32 at) {
        if (res.type == THREAD_GROUP_SHARED_MEMORY) return m_.op(OpAccessChain, m_.pointer(Workgroup, m_.uint()), {r.var, at});
        return m_.op(OpAccessChain, m_.pointer(StorageBuffer, m_.uint()), {r.var, m_.cu(0), at});
    }
    u32 plus(u32 a, u32 k) { return k ? m_.op(OpIAdd, m_.uint(), {a, m_.cu(k)}) : a; }

    // How many elements of a large typed buffer so many words are.
    u32 elements(const Resource& r, u32 words) {
        const Texel f = texel(r.large);
        return m_.op(OpUDiv, m_.uint(), {m_.op(OpIMul, m_.uint(), {words, m_.cu(4)}), m_.cu(f.count * f.bits / 8u)});
    }
    // An element of a typed buffer that is too large for a texel buffer: what the GPU's texture unit would have made of it.
    // Outside of the buffer there is only nought; programs count on that for the edges of what they keep there.
    u32 from_words(const Operand& res, const Resource& r, u32 element) {
        const Texel f = texel(r.large);
        const u32 size = f.count * f.bits / 8u, inside = m_.op(OpULessThan, m_.bool_(), {element, elements(r, m_.op(OpArrayLength, m_.uint(), {r.var, 0}))});
        const u32 first = m_.op(OpSelect, m_.uint(), {inside, m_.op(OpIMul, m_.uint(), {element, m_.cu(size)}), m_.cu(0)});
        std::vector<u32> p;
        u32 word = 0, last = ~0u;
        for (u32 i = 0; i < 4; ++i) {
            if (i >= f.count) {
                p.push_back(i < 3 ? (r.t == F ? m_.cf(0) : r.t == I ? m_.ci(0) : m_.cu(0)) : (r.t == F ? m_.cf(1) : r.t == I ? m_.ci(1) : m_.cu(1)));
                continue;
            }
            const u32 byte = i * f.bits / 8u;
            if (size < 4 || byte / 4 != last) {  // elements of a byte or two begin anywhere in a word
                const u32 at = m_.op(OpShiftRightLogical, m_.uint(), {plus(first, byte), m_.cu(2)});
                word = m_.op(OpLoad, m_.uint(), {word_pointer(res, r, at)});
                last = byte / 4;
            }
            u32 v = word;
            if (f.bits < 32) {  // up to the top of the word, and down again with the sign or without
                const u32 bit = m_.op(OpShiftLeftLogical, m_.uint(), {m_.op(OpBitwiseAnd, m_.uint(), {plus(first, byte), m_.cu(3)}), m_.cu(3)});
                const u32 above = m_.op(OpISub, m_.uint(), {m_.cu(32u - f.bits), bit});
                v = m_.op(OpShiftLeftLogical, m_.uint(), {v, above});
                if (f.kind == Texel::Signed) v = m_.op(OpBitcast, m_.uint(), {m_.op(OpShiftRightArithmetic, m_.sint(), {m_.op(OpBitcast, m_.sint(), {v}), m_.cu(32u - f.bits)})});
                else v = m_.op(OpShiftRightLogical, m_.uint(), {v, m_.cu(32u - f.bits)});
            }
            v = m_.op(OpSelect, m_.uint(), {inside, v, m_.cu(0)});
            if (f.kind == Texel::Part) v = m_.op(OpFDiv, m_.f32(), {m_.op(OpConvertUToF, m_.f32(), {v}), m_.cf(f.bits == 8 ? 255.f : 65535.f)});
            else if (f.kind == Texel::Float && f.bits == 16) v = part(m_.glsl(UnpackHalf2x16, m_.f32(2), {v}), 0, F);
            else if (r.t == F) v = m_.op(OpBitcast, m_.f32(), {v});
            else if (r.t == I) v = m_.op(OpBitcast, m_.sint(), {v});
            p.push_back(v);
        }
        return vec(p, r.t);
    }

    bool memory(u32 op, u32 token) {
        (void)token;
        switch (op) {
        case LD_RAW: case LD_STRUCTURED: {
            Operand to = operand(), at = operand(), off;
            if (op == LD_STRUCTURED) off = operand();
            Operand res = operand();
            Resource& r = resource(res);
            u32 w = op == LD_STRUCTURED ? word(r, scalar(at, U), scalar(off, U)) : word(r, 0, scalar(at, U));
            std::vector<u32> p;
            for (u32 i = 0; i < 4; ++i)
                if (to.mask >> i & 1) p.push_back(m_.op(OpLoad, m_.uint(), {word_pointer(res, r, plus(w, res.swizzle[i]))}));
            store(to, vec(p, U), U);
            return true;
        }
        case STORE_RAW: case STORE_STRUCTURED: {
            Operand res = operand(), at = operand(), off;
            if (op == STORE_STRUCTURED) off = operand();
            Operand v = operand();
            Resource& r = resource(res);
            u32 w = op == STORE_STRUCTURED ? word(r, scalar(at, U), scalar(off, U)) : word(r, 0, scalar(at, U));
            u32 k = 0;
            for (u32 i = 0; i < 4; ++i)
                if (res.mask >> i & 1) m_.put(OpStore, {word_pointer(res, r, plus(w, k++)), src(v, 1u << i, U)});
            return true;
        }
        case IMM_ALLOC: case IMM_CONSUME: {
            Operand to = operand(), res = operand();
            Resource& r = resource(res);
            if (!r.counter) fail("a counter that was not declared");
            u32 p = m_.op(OpAccessChain, m_.pointer(StorageBuffer, m_.uint()), {r.counter, m_.cu(0), m_.cu(0)});
            u32 v = m_.op(op == IMM_ALLOC ? OpAtomicIAdd : OpAtomicISub, m_.uint(), {p, m_.cu(1), m_.cu(0), m_.cu(1)});
            if (op == IMM_CONSUME) v = m_.op(OpISub, m_.uint(), {v, m_.cu(1)});
            store(to, v, U);
            return true;
        }
        }
        if (op < ATOMIC_AND || op > IMM_UMIN) return false;
        bool gives = op >= IMM_IADD;
        Operand to;
        if (gives) to = operand();
        Operand res = operand(), at = operand();
        Resource& r = resource(res);
        u32 p;
        bool typed = r.kind == Kind::Image || r.kind == Kind::ImageBuffer;
        if (typed && res.type == UNORDERED_ACCESS_VIEW) {
            p = m_.op(OpImageTexelPointer, m_.pointer(Storage(11), type(r.t, 1)), {r.var, src(at, low(coords(r.dim)), I), m_.cu(0)});
        } else if (r.stride) {  // the address has the element in x and the byte in y
            p = word_pointer(res, r, word(r, src(at, 1, U), src(at, 2, U)));
        } else {
            p = word_pointer(res, r, word(r, 0, scalar(at, U)));
        }
        T t = typed ? r.t : U;
        u32 ty = type(t, 1), scope = m_.cu(res.type == THREAD_GROUP_SHARED_MEMORY ? 2 : 1), none = m_.cu(0), v;
        if (op == ATOMIC_CMP_STORE || op == IMM_CMP_EXCH) {
            u32 cmp = scalar(operand(), t), x = scalar(operand(), t);
            v = m_.op(OpAtomicCompareExchange, ty, {p, scope, none, none, x, cmp});
        } else {
            u32 x = scalar(operand(), t);
            Op o;
            switch (op) {
            case ATOMIC_AND: case IMM_AND: o = OpAtomicAnd; break;
            case ATOMIC_OR: case IMM_OR: o = OpAtomicOr; break;
            case ATOMIC_XOR: case IMM_XOR: o = OpAtomicXor; break;
            case ATOMIC_IADD: case IMM_IADD: o = OpAtomicIAdd; break;
            case ATOMIC_IMAX: case IMM_IMAX: o = OpAtomicSMax; break;
            case ATOMIC_IMIN: case IMM_IMIN: o = OpAtomicSMin; break;
            case ATOMIC_UMAX: case IMM_UMAX: o = OpAtomicUMax; break;
            case ATOMIC_UMIN: case IMM_UMIN: o = OpAtomicUMin; break;
            default: o = OpAtomicExchange; break;
            }
            v = m_.op(o, ty, {p, scope, none, x});
        }
        if (gives) store(to, v, t);
        return true;
    }

    // ---- arithmetic ----

    void compare(Op o, T t) {
        Operand to = operand(), a = operand(), b = operand();
        int n = count(to.mask);
        u32 x = src(a, to.mask, t), y = src(b, to.mask, t);
        store(to, m_.op(OpSelect, m_.uint(n), {m_.op(o, m_.bool_(n), {x, y}), us(~0u, n), us(0, n)}), U);
    }
    void binary(Op o, T t, bool sat = false) {
        Operand to = operand(), a = operand(), b = operand();
        int n = count(to.mask);
        u32 x = src(a, to.mask, t), y = src(b, to.mask, t);
        store(to, m_.op(o, type(t, n), {x, y}), t, sat);
    }
    void binary(Glsl f, T t, bool sat = false) {
        Operand to = operand(), a = operand(), b = operand();
        int n = count(to.mask);
        u32 x = src(a, to.mask, t), y = src(b, to.mask, t);
        store(to, m_.glsl(f, type(t, n), {x, y}), t, sat);
    }
    void unary(Op o, T from, T t, bool sat = false) {
        Operand to = operand(), a = operand();
        int n = count(to.mask);
        store(to, m_.op(o, type(t, n), {src(a, to.mask, from)}), t, sat);
    }
    void unary(Glsl f, T from, T t, bool sat = false) {
        Operand to = operand(), a = operand();
        int n = count(to.mask);
        store(to, m_.glsl(f, type(t, n), {src(a, to.mask, from)}), t, sat);
    }
    void shift(Op o, T t) {
        Operand to = operand(), a = operand(), b = operand();
        int n = count(to.mask);
        u32 by = m_.op(OpBitwiseAnd, m_.uint(n), {src(b, to.mask, U), us(31, n)});
        store(to, m_.op(o, type(t, n), {src(a, to.mask, t), by}), t);
    }

    void arithmetic(u32 op, u32 token, bool sat) {
        switch (op) {
        case MOV: {
            Operand to = operand(), a = operand();
            store(to, src(a, to.mask, F), F, sat);
            return;
        }
        case MOVC: {
            Operand to = operand(), c = operand(), a = operand(), b = operand();
            int n = count(to.mask);
            u32 cond = m_.op(OpINotEqual, m_.bool_(n), {src(c, to.mask, U), us(0, n)});
            store(to, m_.op(OpSelect, m_.f32(n), {cond, src(a, to.mask, F), src(b, to.mask, F)}), F, sat);
            return;
        }
        case SWAPC: {
            Operand to0 = operand(), to1 = operand(), c = operand(), a = operand(), b = operand();
            int n = count(to0.mask), k = count(to1.mask);
            u32 v0 = m_.op(OpSelect, m_.f32(n), {m_.op(OpINotEqual, m_.bool_(n), {src(c, to0.mask, U), us(0, n)}), src(b, to0.mask, F), src(a, to0.mask, F)});
            u32 v1 = m_.op(OpSelect, m_.f32(k), {m_.op(OpINotEqual, m_.bool_(k), {src(c, to1.mask, U), us(0, k)}), src(a, to1.mask, F), src(b, to1.mask, F)});
            store(to0, v0, F, sat);
            store(to1, v1, F, sat);
            return;
        }
        case ADD: return binary(OpFAdd, F, sat);
        case MUL: return binary(OpFMul, F, sat);
        case DIV: return binary(OpFDiv, F, sat);
        case MIN: return binary(NMin, F, sat);
        case MAX: return binary(NMax, F, sat);
        case MAD: {
            Operand to = operand(), a = operand(), b = operand(), c = operand();
            int n = count(to.mask);
            u32 p = m_.op(OpFMul, m_.f32(n), {src(a, to.mask, F), src(b, to.mask, F)});
            store(to, m_.op(OpFAdd, m_.f32(n), {p, src(c, to.mask, F)}), F, sat);
            return;
        }
        case DP2: case DP3: case DP4: {
            Operand to = operand(), a = operand(), b = operand();
            u32 m = op == DP2 ? 3 : op == DP3 ? 7 : 15;
            u32 v = m_.op(OpDot, m_.f32(), {src(a, m, F), src(b, m, F)});
            int n = count(to.mask);
            store(to, n == 1 ? v : m_.op(OpCompositeConstruct, m_.f32(n), std::vector<u32>(n, v)), F, sat);
            return;
        }
        case RCP: {
            Operand to = operand(), a = operand();
            int n = count(to.mask);
            store(to, m_.op(OpFDiv, m_.f32(n), {fs(1, n), src(a, to.mask, F)}), F, sat);
            return;
        }
        case SQRT: return unary(Sqrt, F, F, sat);
        case RSQ: return unary(InverseSqrt, F, F, sat);
        case EXP: return unary(Exp2, F, F, sat);
        case LOG: return unary(Log2, F, F, sat);
        case FRC: return unary(Fract, F, F, sat);
        case ROUND_NE: return unary(RoundEven, F, F, sat);
        case ROUND_NI: return unary(Floor, F, F, sat);
        case ROUND_PI: return unary(Ceil, F, F, sat);
        case ROUND_Z: return unary(Trunc, F, F, sat);
        case DERIV_RTX: return unary(OpDPdx, F, F, sat);
        case DERIV_RTY: return unary(OpDPdy, F, F, sat);
        case DERIV_RTX_COARSE: m_.cap(51); return unary(OpDPdxCoarse, F, F, sat);
        case DERIV_RTY_COARSE: m_.cap(51); return unary(OpDPdyCoarse, F, F, sat);
        case DERIV_RTX_FINE: m_.cap(51); return unary(OpDPdxFine, F, F, sat);
        case DERIV_RTY_FINE: m_.cap(51); return unary(OpDPdyFine, F, F, sat);
        case SINCOS: {
            Operand s = operand(), c = operand(), a = operand();
            u32 vs = s.type == NUL ? 0 : m_.glsl(Sin, m_.f32(count(s.mask)), {src(a, s.mask, F)});
            u32 vc = c.type == NUL ? 0 : m_.glsl(Cos, m_.f32(count(c.mask)), {src(a, c.mask, F)});
            if (vs) store(s, vs, F, sat);
            if (vc) store(c, vc, F, sat);
            return;
        }
        case EQ: return compare(OpFOrdEqual, F);
        case NE: return compare(OpFUnordNotEqual, F);
        case LT: return compare(OpFOrdLessThan, F);
        case GE: return compare(OpFOrdGreaterThanEqual, F);
        case IEQ: return compare(OpIEqual, U);
        case INE: return compare(OpINotEqual, U);
        case ILT: return compare(OpSLessThan, I);
        case IGE: return compare(OpSGreaterThanEqual, I);
        case ULT: return compare(OpULessThan, U);
        case UGE: return compare(OpUGreaterThanEqual, U);
        case IADD: return binary(OpIAdd, I);
        case AND: return binary(OpBitwiseAnd, U);
        case OR: return binary(OpBitwiseOr, U);
        case XOR: return binary(OpBitwiseXor, U);
        case NOT: return unary(OpNot, U, U);
        case INEG: return unary(OpSNegate, I, I);
        case IMAX: return binary(SMax, I);
        case IMIN: return binary(SMin, I);
        case UMAX: return binary(spv::UMax, U);
        case UMIN: return binary(spv::UMin, U);
        case ISHL: return shift(OpShiftLeftLogical, U);
        case USHR: return shift(OpShiftRightLogical, U);
        case ISHR: return shift(OpShiftRightArithmetic, I);
        case ITOF: return unary(OpConvertSToF, I, F);
        case UTOF: return unary(OpConvertUToF, U, F);
        case FTOI:
        case FTOU: {  // out of range goes to the nearest there is, and not a number to nought
            Operand to = operand(), a = operand();
            int n = count(to.mask);
            T t = op == FTOI ? I : U;
            u32 x = src(a, to.mask, F), z = m_.op(OpSelect, m_.f32(n), {m_.op(OpFOrdEqual, m_.bool_(n), {x, x}), x, fs(0, n)});
            u32 most = fs(t == I ? 2147483520.f : 4294967040.f, n), least = fs(t == I ? -2147483648.f : 0.f, n);
            u32 v = m_.op(t == I ? OpConvertFToS : OpConvertFToU, type(t, n), {m_.glsl(NClamp, m_.f32(n), {z, least, most})});
            u32 over = m_.op(OpFOrdGreaterThan, m_.bool_(n), {z, most});
            store(to, m_.op(OpSelect, type(t, n), {over, t == I ? is(0x7FFFFFFF, n) : us(~0u, n), v}), t);
            return;
        }
        case IMUL:
        case UMUL: {
            Operand hi = operand(), lo = operand(), a = operand(), b = operand();
            T t = op == IMUL ? I : U;
            if (hi.type != NUL)
                for (u32 i = 0; i < 1; ++i) {
                    int n = count(hi.mask);
                    u32 both = m_.own_pair(type(t, n));
                    u32 v = m_.op(op == IMUL ? OpSMulExtended : OpUMulExtended, both, {src(a, hi.mask, t), src(b, hi.mask, t)});
                    u32 h = m_.op(OpCompositeExtract, type(t, n), {v, 1});
                    if (lo.type != NUL) {
                        int k = count(lo.mask);
                        u32 l = m_.op(OpIMul, type(t, k), {src(a, lo.mask, t), src(b, lo.mask, t)});
                        store(hi, h, t);
                        store(lo, l, t);
                        return;
                    }
                    store(hi, h, t);
                    return;
                }
            int k = count(lo.mask);
            store(lo, m_.op(OpIMul, type(t, k), {src(a, lo.mask, t), src(b, lo.mask, t)}), t);
            return;
        }
        case IMAD:
        case UMAD: {
            Operand to = operand(), a = operand(), b = operand(), c = operand();
            int n = count(to.mask);
            u32 p = m_.op(OpIMul, m_.sint(n), {src(a, to.mask, I), src(b, to.mask, I)});
            store(to, m_.op(OpIAdd, m_.sint(n), {p, src(c, to.mask, I)}), I);
            return;
        }
        case UDIV: {
            Operand q = operand(), r = operand(), a = operand(), b = operand();
            u32 vq = 0, vr = 0;
            for (int k = 0; k < 2; ++k) {  // dividing by nought gives all ones
                const Operand& to = k ? r : q;
                if (to.type == NUL) continue;
                int n = count(to.mask);
                u32 x = src(a, to.mask, U), y = src(b, to.mask, U);
                u32 bad = m_.op(OpIEqual, m_.bool_(n), {y, us(0, n)});
                u32 v = m_.op(k ? OpUMod : OpUDiv, m_.uint(n), {x, m_.op(OpSelect, m_.uint(n), {bad, us(1, n), y})});
                (k ? vr : vq) = m_.op(OpSelect, m_.uint(n), {bad, us(~0u, n), v});
            }
            if (vq) store(q, vq, U);
            if (vr) store(r, vr, U);
            return;
        }
        case UADDC:
        case USUBB: {
            Operand to = operand(), carry = operand(), a = operand(), b = operand();
            const Operand& d = to.type == NUL ? carry : to;
            int n = count(d.mask);
            u32 v = m_.op(op == UADDC ? OpIAddCarry : OpISubBorrow, m_.own_pair(m_.uint(n)), {src(a, d.mask, U), src(b, d.mask, U)});
            u32 low_part = m_.op(OpCompositeExtract, m_.uint(n), {v, 0}), high = m_.op(OpCompositeExtract, m_.uint(n), {v, 1});
            store(to, low_part, U);
            store(carry, high, U);
            return;
        }
        case COUNTBITS: return unary(OpBitCount, U, U);
        case BFREV: return unary(OpBitReverse, U, U);
        case FIRSTBIT_LO: return unary(FindILsb, U, U);
        case FIRSTBIT_HI:
        case FIRSTBIT_SHI: {  // counted from the top; Vulkan counts from the bottom
            Operand to = operand(), a = operand();
            int n = count(to.mask);
            T t = op == FIRSTBIT_HI ? U : I;
            u32 v = as(m_.glsl(op == FIRSTBIT_HI ? FindUMsb : FindSMsb, type(t, n), {src(a, to.mask, t)}), t, U, n);
            u32 none = m_.op(OpIEqual, m_.bool_(n), {v, us(~0u, n)});
            store(to, m_.op(OpSelect, m_.uint(n), {none, v, m_.op(OpISub, m_.uint(n), {us(31, n), v})}), U);
            return;
        }
        case UBFE:
        case IBFE: {
            Operand to = operand(), width = operand(), offset = operand(), a = operand();
            T t = op == IBFE ? I : U;
            std::vector<u32> p;
            for (u32 i = 0; i < 4; ++i) {  // Vulkan takes one width and offset for all components, and they have to fit
                if (!(to.mask >> i & 1)) continue;
                u32 w = m_.op(OpBitwiseAnd, m_.uint(), {src(width, 1u << i, U), m_.cu(31)});
                u32 o = m_.op(OpBitwiseAnd, m_.uint(), {src(offset, 1u << i, U), m_.cu(31)});
                u32 fits = m_.glsl(spv::UMin, m_.uint(), {w, m_.op(OpISub, m_.uint(), {m_.cu(32), o})});
                p.push_back(m_.op(op == IBFE ? OpBitFieldSExtract : OpBitFieldUExtract, type(t, 1), {src(a, 1u << i, t), o, fits}));
            }
            store(to, vec(p, t), t);
            return;
        }
        case BFI: {
            Operand to = operand(), width = operand(), offset = operand(), a = operand(), b = operand();
            std::vector<u32> p;
            for (u32 i = 0; i < 4; ++i) {
                if (!(to.mask >> i & 1)) continue;
                u32 w = m_.op(OpBitwiseAnd, m_.uint(), {src(width, 1u << i, U), m_.cu(31)});
                u32 o = m_.op(OpBitwiseAnd, m_.uint(), {src(offset, 1u << i, U), m_.cu(31)});
                u32 fits = m_.glsl(spv::UMin, m_.uint(), {w, m_.op(OpISub, m_.uint(), {m_.cu(32), o})});
                p.push_back(m_.op(OpBitFieldInsert, m_.uint(), {src(b, 1u << i, U), src(a, 1u << i, U), o, fits}));
            }
            store(to, vec(p, U), U);
            return;
        }
        case MSAD: {  // the differences of four bytes, added up; a byte of the reference that is 0 does not count
            Operand to = operand(), reference = operand(), a = operand(), more = operand();
            std::vector<u32> p;
            for (u32 i = 0; i < 4; ++i) {
                if (!(to.mask >> i & 1)) continue;
                u32 x = src(reference, 1u << i, U), y = src(a, 1u << i, U), all = src(more, 1u << i, U);
                for (u32 bit = 0; bit < 32; bit += 8) {
                    u32 r = m_.op(OpBitFieldUExtract, m_.uint(), {x, m_.cu(bit), m_.cu(8)}), s = m_.op(OpBitFieldUExtract, m_.uint(), {y, m_.cu(bit), m_.cu(8)});
                    u32 far = m_.op(OpISub, m_.uint(), {m_.glsl(spv::UMax, m_.uint(), {r, s}), m_.glsl(spv::UMin, m_.uint(), {r, s})});
                    u32 counts = m_.op(OpINotEqual, m_.bool_(), {r, m_.cu(0)});
                    all = m_.op(OpIAdd, m_.uint(), {all, m_.op(OpSelect, m_.uint(), {counts, far, m_.cu(0)})});
                }
                p.push_back(all);
            }
            store(to, vec(p, U), U);
            return;
        }
        case F32TOF16:
        case F16TOF32: {
            Operand to = operand(), a = operand();
            std::vector<u32> p;
            for (u32 i = 0; i < 4; ++i) {
                if (!(to.mask >> i & 1)) continue;
                if (op == F32TOF16) p.push_back(m_.glsl(PackHalf2x16, m_.uint(), {m_.op(OpCompositeConstruct, m_.f32(2), {src(a, 1u << i, F), m_.cf(0)})}));
                else p.push_back(part(m_.glsl(UnpackHalf2x16, m_.f32(2), {src(a, 1u << i, U)}), 0, F));
            }
            T t = op == F32TOF16 ? U : F;
            store(to, vec(p, t), t);
            return;
        }
        case EVAL_SNAPPED:
        case EVAL_SAMPLE_INDEX:
        case EVAL_CENTROID: {
            Operand to = operand(), a = operand();
            m_.cap(52);  // InterpolationFunction
            Reg& r = input(a.idx[0].imm);
            if (r.storage != Input) fail("interpolation of an indexed input");
            u32 v;
            if (op == EVAL_CENTROID) v = m_.glsl(InterpolateAtCentroid, m_.f32(4), {r.link});
            else if (op == EVAL_SAMPLE_INDEX) v = m_.glsl(InterpolateAtSample, m_.f32(4), {r.link, scalar(operand(), I)});
            else {
                u32 o = m_.op(OpConvertSToF, m_.f32(2), {src(operand(), 3, I)});
                v = m_.glsl(InterpolateAtOffset, m_.f32(4), {r.link, m_.op(OpFMul, m_.f32(2), {o, fs(1 / 16.f, 2)})});
            }
            store4(to, a, v, F);
            return;
        }
        }
        (void)token;
        fail("instruction " + std::to_string(op));
    }

public:
    void prepare() { declare_stream_out(); }
};

}  // namespace

bool reads_words(u32 format) { return texel(format).count; }

bool translate(const u32* code, u32 words, const Key& key, u32 set, std::vector<u32>& out, Info& info, std::string& error) {
    if (words < 2) {
        error = "no code";
        return false;
    }
    Translator t(code, words, key, set, info);
    try {
        t.prepare();
        out = t.run();
    } catch (const Failure& f) {
        error = f.why;
        return false;
    }
    return true;
}

const u32* find_code(const void* container, size_t size, u32& words) {
    auto* p = static_cast<const u32*>(container);
    if (size < 32 || p[0] != 0x43425844) return nullptr;  // "DXBC"
    for (u32 i = 0; i < p[7]; ++i) {
        const u32* c = p + p[8 + i] / 4;
        if (c[0] == 0x58454853 || c[0] == 0x52444853) {  // "SHEX", "SHDR"
            words = c[1] / 4;
            return c + 2;
        }
    }
    return nullptr;
}

}  // namespace dxbc
