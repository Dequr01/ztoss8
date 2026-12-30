// LZMS, the format of .esd images. Two streams share a chunk. From its front a range coder says what kind
// of item comes next, each decision with a probability from the decisions of its kind before. From its back,
// 16 bits at a time, come prefix codes for literals, lengths and offsets, which are made anew from the
// frequencies seen every so many symbols. Beside plain matches there are delta matches, for tables whose
// columns change evenly. At the end the addresses in x86 code are made relative again.
#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

#include "codec.hpp"

namespace setup {
namespace {

constexpr int kOffsetSlots = 799, kLengthSlots = 54, kPowers = 8, kMaxLen = 15;

struct Slots {
    u32 base[kOffsetSlots + 1];
    u8 extra[kOffsetSlots];

    // runs[i]: how many slots in a row are 2^i values wide.
    template <size_t N>
    Slots(const u8 (&runs)[N], u32 end) {
        u32 at = 0, width = 1;
        int slot = 0;
        for (u8 run : runs) {
            for (int k = 0; k < run; ++k) base[slot++] = at += width;
            width <<= 1;
        }
        base[slot] = end;
        for (int s = 0; s < slot; ++s) extra[s] = static_cast<u8>(31 - __builtin_clz(base[s + 1] - base[s]));
        count = slot;
    }
    int count;
};

const Slots& offset_slots() {
    static const u8 runs[] = {9, 0, 9, 7, 10, 15, 15, 20, 20, 30, 33, 40, 42, 45, 60, 73, 80, 85, 95, 105, 6};
    static const Slots s(runs, 0x7FFFFFFF);
    return s;
}

const Slots& length_slots() {
    static const u8 runs[] = {27, 4, 6, 4, 5, 2, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 1};
    static const Slots s(runs, 0x400108AB);
    return s;
}

class RangeDecoder {
public:
    RangeDecoder(const u8* p, const u8* end) : p_(p + 4), end_(end), code_(u32(le16(p)) << 16 | le16(p + 2)) {}

    struct Bit {
        u32 zeros = 48;               // among the last 64 decisions
        u64 recent = 0x55555555;
    };

    int next(Bit& b) {
        if (range_ <= 0xFFFF) {
            range_ <<= 16;
            code_ <<= 16;
            if (p_ < end_) code_ |= le16(p_), p_ += 2;
        }
        const u32 zeros = b.zeros == 0 ? 1 : b.zeros == 64 ? 63 : b.zeros;
        const u32 bound = (range_ >> 6) * zeros;
        const int bit = code_ >= bound;
        if (bit) range_ -= bound, code_ -= bound;
        else range_ = bound;
        b.zeros += static_cast<u32>(b.recent >> 63) - bit;
        b.recent = b.recent << 1 | static_cast<u32>(bit);
        return bit;
    }

private:
    const u8 *p_, *end_;
    u32 range_ = 0xFFFFFFFF, code_;
};

// A kind of decision; its probabilities are chosen by the last few of the same kind.
template <int kStates>
struct Decision {
    RangeDecoder::Bit bits[kStates];
    u32 state = 0;
    int next(RangeDecoder& r) {
        int bit = r.next(bits[state]);
        state = (state << 1 | bit) & (kStates - 1);
        return bit;
    }
};

class BitsFromEnd {
public:
    BitsFromEnd(const u8* begin, const u8* end) : begin_(begin), p_(end) {}
    u32 peek15() {
        fill();
        return static_cast<u32>(buf_ >> 49);
    }
    void skip(int n) {
        buf_ <<= n;
        have_ -= n;
    }
    u32 read(int n) {
        if (!n) return 0;
        fill();
        u32 v = static_cast<u32>(buf_ >> (64 - n));
        skip(n);
        return v;
    }

private:
    void fill() {
        while (have_ <= 48) {
            if (p_ - begin_ >= 2) p_ -= 2, buf_ |= u64(le16(p_)) << (48 - have_);
            have_ += 16;
        }
    }
    const u8 *begin_, *p_;
    u64 buf_ = 0;
    int have_ = 0;
};

// Lengths of at most 15 for these frequencies, none of which is 0.
void code_lengths(const u32* freq, int syms, u8* len) {
    u64 leaf[kOffsetSlots];
    for (int s = 0; s < syms; ++s) leaf[s] = u64(freq[s]) << 16 | static_cast<u32>(s);
    std::sort(leaf, leaf + syms);
    if (syms == 1) {
        len[0] = 1;
        return;
    }
    // Always join the two lightest; among equals a leaf goes first. parent[] is of the inner nodes.
    u64 inner[kOffsetSlots];
    int parent[kOffsetSlots], l = 0, n = 0, made = 0;
    auto lightest = [&]() -> u64 {
        if (l < syms && (n >= made || (leaf[l] >> 16) <= inner[n])) return leaf[l++] >> 16;
        parent[n] = made;
        return inner[n++];
    };
    for (; made < syms - 1; ++made) {
        u64 a = lightest();
        inner[made] = a + lightest();
    }
    // How many codes of each length: splitting a leaf at the inner nodes' depths, from the root down. One that
    // would get too deep splits the deepest leaf that may still be split instead.
    int count[kMaxLen + 2] = {}, depth[kOffsetSlots];
    count[1] = 2;
    depth[syms - 2] = 0;
    for (int i = syms - 3; i >= 0; --i) {
        int d = depth[i] = depth[parent[i]] + 1;
        if (d >= kMaxLen) {
            d = kMaxLen;
            do --d;
            while (!count[d]);
        }
        --count[d];
        count[d + 1] += 2;
    }
    int at = 0;
    for (int d = kMaxLen; d >= 1; --d)
        for (int k = 0; k < count[d]; ++k) len[leaf[at++] & 0xFFFF] = static_cast<u8>(d);
}

template <int kSyms, int kEvery, int kFast>
class AdaptiveCode {
public:
    explicit AdaptiveCode(int syms) : syms_(syms) {
        for (int s = 0; s < syms; ++s) freq_[s] = 1;
        make();
    }
    int next(BitsFromEnd& in) {
        int len = 0;
        const int s = code_.find(in.peek15(), len);
        if (s < 0) return -1;
        in.skip(len);
        ++freq_[s];
        if (--left_ == 0) {
            make();
            for (int k = 0; k < syms_; ++k) freq_[k] = (freq_[k] >> 1) + 1;
        }
        return s;
    }

private:
    void make() {
        u8 len[kSyms];
        code_lengths(freq_, syms_, len);
        code_.make(len, syms_);
        left_ = kEvery;
    }
    PrefixCode<kSyms, kMaxLen, kFast> code_;
    u32 freq_[kSyms];
    int syms_, left_ = 0;
};

// Undoes what the compressor did to x86 code: the target of a call or an access relative to the instruction is
// stored as a position, but only where such targets were seen shortly before.
void undo_x86(u8* data, i32 size) {
    constexpr i32 kNear = 1023, kWindow = 65535;
    if (size <= 17) return;
    std::vector<i32> last(65536, -kWindow - 1);  // where the target with these low bits was used
    i32 seen = -kNear - 1;                       // where a target was used again
    // The first byte is never looked at.
    for (i32 i = 1; i < size - 16;) {
        const u8* p = data + i;
        int op = 0;
        i32 reach = kNear;
        switch (*p) {
            case 0x48:
                if ((p[1] == 0x8B && (p[2] == 0x05 || p[2] == 0x0D)) || (p[1] == 0x8D && (p[2] & 7) == 5)) op = 3;
                break;
            case 0x4C:
                if (p[1] == 0x8D && (p[2] & 7) == 5) op = 3;
                break;
            case 0xE8:
                op = 1;
                reach = kNear / 2;
                break;
            case 0xE9:
                i += 5;
                continue;
            case 0xF0:
                if (p[1] == 0x83 && p[2] == 0x05) op = 3;
                break;
            case 0xFF:
                if (p[1] == 0x15) op = 2;
                break;
        }
        if (!op) {
            ++i;
            continue;
        }
        u8* t = data + i + op;
        if (i - seen <= reach) {
            u32 v = le32(t) - static_cast<u32>(i);
            for (int k = 0; k < 4; ++k) t[k] = static_cast<u8>(v >> (8 * k));
        }
        const u16 target = static_cast<u16>(i + le16(t));
        i += op + 3;
        if (i - last[target] <= kWindow) seen = i;
        last[target] = i;
        ++i;
    }
}

struct Decoder {
    RangeDecoder range;
    BitsFromEnd bits;
    Decision<16> main;
    Decision<32> match;
    Decision<64> lz, lz_rep[2], delta, delta_rep[2];
    AdaptiveCode<256, 1024, 10> literal{256};
    AdaptiveCode<kLengthSlots, 512, 9> length{kLengthSlots};
    AdaptiveCode<kOffsetSlots, 1024, 11> lz_offset, delta_offset;
    AdaptiveCode<kPowers, 512, 7> power{kPowers};

    Decoder(const u8* in, size_t n, int offsets) : range(in, in + n), bits(in, in + n), lz_offset(offsets), delta_offset(offsets) {}

    template <typename Code>
    i32 value(Code& code, const Slots& slots) {
        int s = code.next(bits);
        if (s < 0) return -1;
        return static_cast<i32>(slots.base[s] + bits.read(slots.extra[s]));
    }

    // The sources used last, newest first. One that has just been used by the item before is passed over: it
    // would have been continued.
    static u64 pick(u64 (&recent)[4], int which, bool again) {
        const int i = which + again;
        const u64 v = recent[i];
        for (int k = i; k > 0; --k) recent[k] = recent[k - 1];
        recent[0] = v;
        return v;
    }
    static void push(u64 (&recent)[4], u64 v) {
        for (int k = 3; k > 0; --k) recent[k] = recent[k - 1];
        recent[0] = v;
    }

    bool run(u8* out, size_t size) {
        const Slots &offsets = offset_slots(), &lengths = length_slots();
        u64 lz_recent[4] = {1, 2, 3, 4}, delta_recent[4] = {1, 2, 3, 4};
        enum { Literal, Lz, Delta } before = Literal;
        u8 *p = out, *end = out + size;
        while (p < end) {
            if (!main.next(range)) {
                int s = literal.next(bits);
                if (s < 0) return false;
                *p++ = static_cast<u8>(s);
                before = Literal;
            } else if (!match.next(range)) {
                u64 from;
                if (!lz.next(range)) {
                    i32 o = value(lz_offset, offsets);
                    if (o < 0) return false;
                    push(lz_recent, from = static_cast<u32>(o));
                } else {
                    int which = !lz_rep[0].next(range) ? 0 : !lz_rep[1].next(range) ? 1 : 2;
                    from = pick(lz_recent, which, before == Lz);
                }
                before = Lz;
                i32 n = value(length, lengths);
                if (n <= 0 || n > end - p || from > static_cast<u64>(p - out)) return false;
                const u8* q = p - from;
                if (from >= static_cast<u32>(n)) std::memcpy(p, q, static_cast<size_t>(n)), p += n;
                else
                    while (n--) *p++ = *q++;
            } else {
                u64 pair;
                if (!delta.next(range)) {
                    int w = power.next(bits);
                    if (w < 0) return false;
                    i32 o = value(delta_offset, offsets);
                    if (o < 0) return false;
                    push(delta_recent, pair = u64(w) << 32 | static_cast<u32>(o));
                } else {
                    int which = !delta_rep[0].next(range) ? 0 : !delta_rep[1].next(range) ? 1 : 2;
                    pair = pick(delta_recent, which, before == Delta);
                }
                before = Delta;
                i32 n = value(length, lengths);
                const u64 span = 1ull << (pair >> 32), from = (pair & 0xFFFFFFFF) << (pair >> 32);
                if (n <= 0 || n > end - p || from + span > static_cast<u64>(p - out)) return false;
                for (; n--; ++p) *p = static_cast<u8>(p[-static_cast<ptrdiff_t>(from)] + p[-static_cast<ptrdiff_t>(span)] -
                                                      p[-static_cast<ptrdiff_t>(from + span)]);
            }
        }
        return true;
    }
};

}  // namespace

bool lzms(const u8* in, size_t in_size, u8* out, size_t out_size) {
    if (in_size < 4 || in_size & 1 || out_size > 0x7FFFFFFE) return false;
    // Only as many slots as offsets in a chunk of this size need.
    const Slots& s = offset_slots();
    int slots = 0;
    if (out_size >= 2)
        slots = static_cast<int>(std::upper_bound(s.base, s.base + s.count, static_cast<u32>(out_size - 1)) - s.base);
    auto d = std::make_unique<Decoder>(in, in_size, std::max(slots, 1));
    if (!d->run(out, out_size)) return false;
    undo_x86(out, static_cast<i32>(out_size));
    return true;
}

}  // namespace setup
