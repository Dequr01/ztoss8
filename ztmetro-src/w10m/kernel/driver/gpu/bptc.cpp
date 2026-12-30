#include "bptc.hpp"

#include <cstring>
#include <utility>

namespace bptc {
namespace {

// Which half each texel belongs to, texel 0 in the lowest bit.
constexpr uint16_t kTwo[64] = {
    0xCCCC, 0x8888, 0xEEEE, 0xECC8, 0xC880, 0xFEEC, 0xFEC8, 0xEC80, 0xC800, 0xFFEC, 0xFE80, 0xE800, 0xFFE8, 0xFF00, 0xFFF0, 0xF000,
    0xF710, 0x008E, 0x7100, 0x08CE, 0x008C, 0x7310, 0x3100, 0x8CCE, 0x088C, 0x3110, 0x6666, 0x366C, 0x17E8, 0x0FF0, 0x718E, 0x399C,
    0xAAAA, 0xF0F0, 0x5A5A, 0x33CC, 0x3C3C, 0x55AA, 0x9696, 0xA55A, 0x73CE, 0x13C8, 0x324C, 0x3BDC, 0x6996, 0xC33C, 0x9966, 0x0660,
    0x0272, 0x04E4, 0x4E40, 0x2720, 0xC936, 0x936C, 0x39C6, 0x639C, 0x9336, 0x9CC6, 0x817E, 0xE718, 0xCCF0, 0x0FCC, 0x7744, 0xEE22};
// The same for three parts, two bits each.
constexpr uint32_t kThree[64] = {
    0xAA685050, 0x6A5A5040, 0x5A5A4200, 0x5450A0A8, 0xA5A50000, 0xA0A05050, 0x5555A0A0, 0x5A5A5050, 0xAA550000, 0xAA555500, 0xAAAA5500,
    0x90909090, 0x94949494, 0xA4A4A4A4, 0xA9A59450, 0x2A0A4250, 0xA5945040, 0x0A425054, 0xA5A5A500, 0x55A0A0A0, 0xA8A85454, 0x6A6A4040,
    0xA4A45000, 0x1A1A0500, 0x0050A4A4, 0xAAA59090, 0x14696914, 0x69691400, 0xA08585A0, 0xAA821414, 0x50A4A450, 0x6A5A0200, 0xA9A58000,
    0x5090A0A8, 0xA8A09050, 0x24242424, 0x00AA5500, 0x24924924, 0x24499224, 0x50A50A50, 0x500AA550, 0xAAAA4444, 0x66660000, 0xA5A0A5A0,
    0x50A050A0, 0x69286928, 0x44AAAA44, 0x66666600, 0xAA444444, 0x54A854A8, 0x95809580, 0x96969600, 0xA85454A8, 0x80959580, 0xAA141414,
    0x96960000, 0xAAAA1414, 0xA05050A0, 0xA0A5A5A0, 0x96000000, 0x40804080, 0xA9A8A9A8, 0xAAAAAA44, 0x2A4A5254};
// The texels whose index has a bit less: of the second of two parts, of the second and third of three.
constexpr uint8_t kAnchor2[64] = {15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2,  8,  2, 2, 8,
                                  8,  15, 2,  8,  2,  2,  8,  8,  2,  2,  15, 15, 6,  8,  2,  8,  15, 15, 2, 8, 2, 2,
                                  2,  15, 15, 6,  6,  2,  6,  8,  15, 15, 2,  2,  15, 15, 15, 15, 15, 2,  2, 15};
constexpr uint8_t kAnchor3a[64] = {3, 3, 15, 15, 8, 3, 15, 15, 8,  8, 6, 6,  6,  5,  3, 3,  3, 3,  8, 15, 3, 3,
                                   6, 10, 5, 8,  8, 6, 8,  5,  15, 15, 8, 15, 3, 5,  6, 10, 8, 15, 15, 3, 15, 5,
                                   15, 15, 15, 15, 3, 15, 5, 5, 5,  8, 5, 10, 5, 10, 8, 13, 15, 12, 3, 3};
constexpr uint8_t kAnchor3b[64] = {15, 8, 8, 3,  15, 15, 3,  8, 15, 15, 15, 15, 15, 15, 15, 8,  15, 8, 15, 3, 15, 8,
                                   15, 8, 3, 15, 6,  10, 15, 15, 10, 8, 15, 3,  15, 10, 10, 8,  9,  10, 6, 15, 8, 15,
                                   3,  6, 6, 8,  15, 3,  15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 3,  15, 15, 8};
constexpr uint8_t kWeight2[] = {0, 21, 43, 64}, kWeight3[] = {0, 9, 18, 27, 37, 46, 55, 64},
                  kWeight4[] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
const uint8_t* weights(int bits) { return bits == 2 ? kWeight2 : bits == 3 ? kWeight3 : kWeight4; }

struct Bits {
    const uint8_t* p;
    int at = 0;
    uint32_t operator()(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i, ++at) v |= uint32_t(p[at >> 3] >> (at & 7) & 1) << i;
        return v;
    }
};

int part_of(int parts, int shape, int texel) { return parts == 2 ? kTwo[shape] >> texel & 1 : parts == 3 ? kThree[shape] >> (2 * texel) & 3 : 0; }
bool anchor(int parts, int shape, int texel) {
    if (texel == 0) return true;
    if (parts == 2) return texel == kAnchor2[shape];
    if (parts == 3) return texel == kAnchor3a[shape] || texel == kAnchor3b[shape];
    return false;
}

struct Mode7 {
    uint8_t parts, shape, rotation, selector, color, alpha, own_p, shared_p, index, index2;
};
constexpr Mode7 kModes7[8] = {{3, 4, 0, 0, 4, 0, 1, 0, 3, 0}, {2, 6, 0, 0, 6, 0, 0, 1, 3, 0}, {3, 6, 0, 0, 5, 0, 0, 0, 2, 0}, {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
                              {1, 0, 2, 1, 5, 6, 0, 0, 2, 3}, {1, 0, 2, 0, 7, 8, 0, 0, 2, 2}, {1, 0, 0, 0, 7, 7, 1, 0, 4, 0}, {2, 6, 0, 0, 5, 5, 1, 0, 2, 0}};

}  // namespace

void decode_bc7(const uint8_t block[16], uint8_t out[16][4]) {
    int mode = 0;
    while (mode < 8 && !(block[0] >> mode & 1)) ++mode;
    std::memset(out, 0, 64);
    if (mode == 8) return;
    const Mode7& m = kModes7[mode];
    Bits b{block};
    b(mode + 1);
    int shape = int(b(m.shape)), rotation = int(b(m.rotation)), selector = int(b(m.selector));
    int e[6][4];
    for (int c = 0; c < 3; ++c)
        for (int i = 0; i < m.parts * 2; ++i) e[i][c] = int(b(m.color));
    for (int i = 0; i < m.parts * 2; ++i) e[i][3] = m.alpha ? int(b(m.alpha)) : 255;
    int cb = m.color, ab = m.alpha;
    if (m.own_p || m.shared_p) {
        int p[6];
        for (int i = 0; i < m.parts * (m.own_p ? 2 : 1); ++i) p[i] = int(b(1));
        for (int i = 0; i < m.parts * 2; ++i)
            for (int c = 0; c < (m.alpha ? 4 : 3); ++c) e[i][c] = e[i][c] << 1 | p[m.own_p ? i : i / 2];
        ++cb;
        if (ab) ++ab;
    }
    for (int i = 0; i < m.parts * 2; ++i)
        for (int c = 0; c < 4; ++c) {
            int n = c == 3 ? ab : cb;
            if (!n) continue;
            int v = e[i][c] << (8 - n);
            e[i][c] = v | v >> n;
        }
    int first[16], second[16] = {};
    for (int t = 0; t < 16; ++t) first[t] = int(b(m.index - anchor(m.parts, shape, t)));
    if (m.index2)
        for (int t = 0; t < 16; ++t) second[t] = int(b(m.index2 - (t == 0)));
    for (int t = 0; t < 16; ++t) {
        int s = part_of(m.parts, shape, t) * 2;
        int cw = weights(m.index)[first[t]], aw = cw;
        if (m.index2) {
            aw = weights(m.index2)[second[t]];
            if (selector) std::swap(cw, aw);
        }
        for (int c = 0; c < 4; ++c) {
            int w = c == 3 ? aw : cw;
            out[t][c] = uint8_t(((64 - w) * e[s][c] + w * e[s + 1][c] + 32) >> 6);
        }
        if (rotation) std::swap(out[t][3], out[t][rotation - 1]);
    }
}

namespace {

// Where the bits of the endpoints are: a value's name (endpoint 0-3: w x y z; channel r g b),
// then the bits from..to in the order they come.
struct Run {
    uint8_t endpoint, channel, from, to;
};
struct Mode6 {
    uint8_t bits, parts;      // of the first endpoint
    uint8_t delta[3];         // of the others, and whether they are differences
    bool differences;
    Run runs[24];
};
enum { R, G, B };
enum { W, X, Y, Z };
#define END {9, 0, 0, 0}
const Mode6* mode6(int code) {
    static constexpr Mode6 k[] = {
        /* 00 */ {10, 2, {5, 5, 5}, true, {{Y, G, 4, 4}, {Y, B, 4, 4}, {Z, B, 4, 4}, {W, R, 0, 9}, {W, G, 0, 9}, {W, B, 0, 9}, {X, R, 0, 4}, {Z, G, 4, 4}, {Y, G, 0, 3}, {X, G, 0, 4}, {Z, B, 0, 0}, {Z, G, 0, 3}, {X, B, 0, 4}, {Z, B, 1, 1}, {Y, B, 0, 3}, {Y, R, 0, 4}, {Z, B, 2, 2}, {Z, R, 0, 4}, {Z, B, 3, 3}, END}},
        /* 01 */ {7, 2, {6, 6, 6}, true, {{Y, G, 5, 5}, {Z, G, 4, 5}, {W, R, 0, 6}, {Z, B, 0, 1}, {Y, B, 4, 4}, {W, G, 0, 6}, {Y, B, 5, 5}, {Z, B, 2, 2}, {Y, G, 4, 4}, {W, B, 0, 6}, {Z, B, 3, 3}, {Z, B, 5, 5}, {Z, B, 4, 4}, {X, R, 0, 5}, {Y, G, 0, 3}, {X, G, 0, 5}, {Z, G, 0, 3}, {X, B, 0, 5}, {Y, B, 0, 3}, {Y, R, 0, 5}, {Z, R, 0, 5}, END}},
        /* 02 */ {11, 2, {5, 4, 4}, true, {{W, R, 0, 9}, {W, G, 0, 9}, {W, B, 0, 9}, {X, R, 0, 4}, {W, R, 10, 10}, {Y, G, 0, 3}, {X, G, 0, 3}, {W, G, 10, 10}, {Z, B, 0, 0}, {Z, G, 0, 3}, {X, B, 0, 3}, {W, B, 10, 10}, {Z, B, 1, 1}, {Y, B, 0, 3}, {Y, R, 0, 4}, {Z, B, 2, 2}, {Z, R, 0, 4}, {Z, B, 3, 3}, END}},
        /* 06 */ {11, 2, {4, 5, 4}, true, {{W, R, 0, 9}, {W, G, 0, 9}, {W, B, 0, 9}, {X, R, 0, 3}, {W, R, 10, 10}, {Z, G, 4, 4}, {Y, G, 0, 3}, {X, G, 0, 4}, {W, G, 10, 10}, {Z, G, 0, 3}, {X, B, 0, 3}, {W, B, 10, 10}, {Z, B, 1, 1}, {Y, B, 0, 3}, {Y, R, 0, 3}, {Z, B, 0, 0}, {Z, B, 2, 2}, {Z, R, 0, 3}, {Y, G, 4, 4}, {Z, B, 3, 3}, END}},
        /* 0A */ {11, 2, {4, 4, 5}, true, {{W, R, 0, 9}, {W, G, 0, 9}, {W, B, 0, 9}, {X, R, 0, 3}, {W, R, 10, 10}, {Y, B, 4, 4}, {Y, G, 0, 3}, {X, G, 0, 3}, {W, G, 10, 10}, {Z, B, 0, 0}, {Z, G, 0, 3}, {X, B, 0, 4}, {W, B, 10, 10}, {Y, B, 0, 3}, {Y, R, 0, 3}, {Z, B, 1, 1}, {Z, B, 2, 2}, {Z, R, 0, 3}, {Z, B, 4, 4}, {Z, B, 3, 3}, END}},
        /* 0E */ {9, 2, {5, 5, 5}, true, {{W, R, 0, 8}, {Y, B, 4, 4}, {W, G, 0, 8}, {Y, G, 4, 4}, {W, B, 0, 8}, {Z, B, 4, 4}, {X, R, 0, 4}, {Z, G, 4, 4}, {Y, G, 0, 3}, {X, G, 0, 4}, {Z, B, 0, 0}, {Z, G, 0, 3}, {X, B, 0, 4}, {Z, B, 1, 1}, {Y, B, 0, 3}, {Y, R, 0, 4}, {Z, B, 2, 2}, {Z, R, 0, 4}, {Z, B, 3, 3}, END}},
        /* 12 */ {8, 2, {6, 5, 5}, true, {{W, R, 0, 7}, {Z, G, 4, 4}, {Y, B, 4, 4}, {W, G, 0, 7}, {Z, B, 2, 2}, {Y, G, 4, 4}, {W, B, 0, 7}, {Z, B, 3, 3}, {Z, B, 4, 4}, {X, R, 0, 5}, {Y, G, 0, 3}, {X, G, 0, 4}, {Z, B, 0, 0}, {Z, G, 0, 3}, {X, B, 0, 4}, {Z, B, 1, 1}, {Y, B, 0, 3}, {Y, R, 0, 5}, {Z, R, 0, 5}, END}},
        /* 16 */ {8, 2, {5, 6, 5}, true, {{W, R, 0, 7}, {Z, B, 0, 0}, {Y, B, 4, 4}, {W, G, 0, 7}, {Y, G, 5, 5}, {Y, G, 4, 4}, {W, B, 0, 7}, {Z, G, 5, 5}, {Z, B, 4, 4}, {X, R, 0, 4}, {Z, G, 4, 4}, {Y, G, 0, 3}, {X, G, 0, 5}, {Z, G, 0, 3}, {X, B, 0, 4}, {Z, B, 1, 1}, {Y, B, 0, 3}, {Y, R, 0, 4}, {Z, B, 2, 2}, {Z, R, 0, 4}, {Z, B, 3, 3}, END}},
        /* 1A */ {8, 2, {5, 5, 6}, true, {{W, R, 0, 7}, {Z, B, 1, 1}, {Y, B, 4, 4}, {W, G, 0, 7}, {Y, B, 5, 5}, {Y, G, 4, 4}, {W, B, 0, 7}, {Z, B, 5, 5}, {Z, B, 4, 4}, {X, R, 0, 4}, {Z, G, 4, 4}, {Y, G, 0, 3}, {X, G, 0, 4}, {Z, B, 0, 0}, {Z, G, 0, 3}, {X, B, 0, 5}, {Y, B, 0, 3}, {Y, R, 0, 4}, {Z, B, 2, 2}, {Z, R, 0, 4}, {Z, B, 3, 3}, END}},
        /* 1E */ {6, 2, {6, 6, 6}, false, {{W, R, 0, 5}, {Z, G, 4, 4}, {Z, B, 0, 1}, {Y, B, 4, 4}, {W, G, 0, 5}, {Y, G, 5, 5}, {Y, B, 5, 5}, {Z, B, 2, 2}, {Y, G, 4, 4}, {W, B, 0, 5}, {Z, G, 5, 5}, {Z, B, 3, 3}, {Z, B, 5, 5}, {Z, B, 4, 4}, {X, R, 0, 5}, {Y, G, 0, 3}, {X, G, 0, 5}, {Z, G, 0, 3}, {X, B, 0, 5}, {Y, B, 0, 3}, {Y, R, 0, 5}, {Z, R, 0, 5}, END}},
        /* 03 */ {10, 1, {10, 10, 10}, false, {{W, R, 0, 9}, {W, G, 0, 9}, {W, B, 0, 9}, {X, R, 0, 9}, {X, G, 0, 9}, {X, B, 0, 9}, END}},
        /* 07 */ {11, 1, {9, 9, 9}, true, {{W, R, 0, 9}, {W, G, 0, 9}, {W, B, 0, 9}, {X, R, 0, 8}, {W, R, 10, 10}, {X, G, 0, 8}, {W, G, 10, 10}, {X, B, 0, 8}, {W, B, 10, 10}, END}},
        /* 0B */ {12, 1, {8, 8, 8}, true, {{W, R, 0, 9}, {W, G, 0, 9}, {W, B, 0, 9}, {X, R, 0, 7}, {W, R, 11, 10}, {X, G, 0, 7}, {W, G, 11, 10}, {X, B, 0, 7}, {W, B, 11, 10}, END}},
        /* 0F */ {16, 1, {4, 4, 4}, true, {{W, R, 0, 9}, {W, G, 0, 9}, {W, B, 0, 9}, {X, R, 0, 3}, {W, R, 15, 10}, {X, G, 0, 3}, {W, G, 15, 10}, {X, B, 0, 3}, {W, B, 15, 10}, END}},
    };
    static constexpr uint8_t kCodes[] = {0, 1, 2, 6, 0xA, 0xE, 0x12, 0x16, 0x1A, 0x1E, 3, 7, 0xB, 0xF};
    for (int i = 0; i < 14; ++i)
        if (kCodes[i] == code) return &k[i];
    return nullptr;
}

int extend(int v, int bits) { return int(uint32_t(v) << (32 - bits)) >> (32 - bits); }

int unquantize(int v, int bits, bool is_signed) {
    if (!is_signed) {
        if (bits >= 15 || v == 0) return v;
        if (v == (1 << bits) - 1) return 0xFFFF;
        return ((v << 16) + 0x8000) >> bits;
    }
    if (bits >= 16) return v;
    bool minus = v < 0;
    if (minus) v = -v;
    int u = v == 0 ? 0 : v >= (1 << (bits - 1)) - 1 ? 0x7FFF : ((v << 15) + 0x4000) >> (bits - 1);
    return minus ? -u : u;
}

}  // namespace

void decode_bc6h(const uint8_t block[16], bool is_signed, uint16_t out[16][4]) {
    Bits b{block};
    int code = int(b(2));
    if (code >= 2) code |= int(b(3)) << 2;
    const Mode6* m = mode6(code);
    for (int t = 0; t < 16; ++t) out[t][0] = out[t][1] = out[t][2] = 0, out[t][3] = 0x3C00;
    if (!m) return;
    int e[4][3] = {};
    for (const Run* r = m->runs; r->endpoint != 9; ++r) {
        int step = r->to >= r->from ? 1 : -1;
        for (int i = r->from;; i += step) {
            e[r->endpoint][r->channel] |= int(b(1)) << i;
            if (i == r->to) break;
        }
    }
    int shape = m->parts == 2 ? int(b(5)) : 0, mask = m->bits == 16 ? 0xFFFF : (1 << m->bits) - 1;
    for (int c = 0; c < 3; ++c) {
        if (is_signed) e[0][c] = extend(e[0][c], m->bits);
        for (int i = 1; i < m->parts * 2; ++i) {
            if (is_signed || m->differences) e[i][c] = extend(e[i][c], m->delta[c]);
            if (m->differences) {
                e[i][c] = (e[0][c] + e[i][c]) & mask;
                if (is_signed) e[i][c] = extend(e[i][c], m->bits);
            }
        }
        for (int i = 0; i < m->parts * 2; ++i) e[i][c] = unquantize(e[i][c], m->bits, is_signed);
    }
    int bits = m->parts == 2 ? 3 : 4;
    for (int t = 0; t < 16; ++t) {
        int w = weights(bits)[b(bits - anchor(m->parts, shape, t))], s = part_of(m->parts, shape, t) * 2;
        for (int c = 0; c < 3; ++c) {
            int v = ((64 - w) * e[s][c] + w * e[s + 1][c] + 32) >> 6;
            if (!is_signed) out[t][c] = uint16_t(v * 31 >> 6);
            else v = v < 0 ? -((-v * 31) >> 5) : v * 31 >> 5, out[t][c] = v < 0 ? uint16_t(0x8000 | -v) : uint16_t(v);
        }
    }
}

}  // namespace bptc
