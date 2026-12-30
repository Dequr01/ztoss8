// LZX and XPRESS, the formats of .wim images. A chunk is at most 32 KB and stands on its own.
#include <algorithm>
#include <cstring>
#include <memory>

#include "codec.hpp"

namespace setup {
namespace {

// Bits come 16 at a time, the high ones first.
class Bits {
public:
    Bits(const u8* p, const u8* end) : p_(p), end_(end) {}
    u32 peek(int n) {
        fill(n);
        return n ? static_cast<u32>(buf_ >> (64 - n)) : 0;
    }
    void skip(int n) {
        buf_ <<= n;
        have_ -= n;
    }
    u32 read(int n) {
        u32 v = peek(n);
        skip(n);
        return v;
    }
    template <typename Code>
    int symbol(const Code& c, int max) {
        int len = 0, s = c.find(peek(max), len);
        if (s >= 0) skip(len);
        return s;
    }
    // Bytes that stand between the bits: from the next 16-bit unit on, or the one after if none is begun.
    const u8* align() {
        fill(1);
        p_ -= 2 * ((have_ - 1) / 16);
        if (p_ > end_) p_ = end_;
        buf_ = 0;
        have_ = 0;
        return p_;
    }
    void resume(const u8* p) { p_ = p; }
    const u8* next_byte() { return p_ < end_ ? p_++ : nullptr; }
    size_t left() const { return static_cast<size_t>(end_ - p_); }
    const u8* at() const { return p_; }

    void fill(int n) {
        while (have_ < n) {
            if (end_ - p_ >= 2) buf_ |= u64(le16(p_)) << (48 - have_);
            p_ += 2;
            have_ += 16;
        }
    }

private:
    const u8 *p_, *end_;
    u64 buf_ = 0;
    int have_ = 0;
};

bool copy_match(u8* out, size_t& at, size_t size, size_t from, size_t n) {
    if (!from || from > at || n > size - at) return false;
    for (u8* p = out + at; n--; ++p, ++at) *p = p[-static_cast<ptrdiff_t>(from)];
    return true;
}

// Lengths of a code are given as differences to those of the same code in the block before.
bool read_lengths(Bits& in, u8* len, int n) {
    u8 pre[20];
    for (u8& l : pre) l = static_cast<u8>(in.read(4));
    PrefixCode<20, 15, 7> code;
    if (!code.make(pre, 20)) return false;
    for (int i = 0; i < n;) {
        int s = in.symbol(code, 15);
        if (s < 0) return false;
        if (s < 17) {
            len[i] = static_cast<u8>((len[i] + 17 - s) % 17);
            ++i;
            continue;
        }
        int run, v = 0;
        if (s == 17) run = 4 + static_cast<int>(in.read(4));
        else if (s == 18) run = 20 + static_cast<int>(in.read(5));
        else {
            run = 4 + static_cast<int>(in.read(1));
            int d = in.symbol(code, 15);
            if (d < 0 || d > 16) return false;
            v = (len[i] + 17 - d) % 17;
        }
        while (run-- && i < n) len[i++] = static_cast<u8>(v);
    }
    return true;
}

}  // namespace

bool lzx(const u8* in_, size_t in_size, u8* out, size_t size) {
    constexpr int kSlots = 30, kMain = 256 + 8 * kSlots, kLengths = 249;
    Bits in(in_, in_ + in_size);
    u8 main_len[kMain] = {}, length_len[kLengths] = {};
    auto main = std::make_unique<PrefixCode<kMain, 16, 11>>();
    auto lengths = std::make_unique<PrefixCode<kLengths, 16, 9>>();
    PrefixCode<8, 7, 7> aligned;
    u32 recent[3] = {1, 1, 1};
    size_t at = 0;
    while (at < size) {
        const u32 type = in.read(3);
        size_t n = in.read(1) ? 32768 : in.read(16);
        if (!n || n > size - at) return false;
        if (type == 3) {  // not compressed: after the bits, three offsets and the bytes
            const u8* p = in.align();
            if (in.left() < 12 + n) return false;
            for (int k = 0; k < 3; ++k) recent[k] = le32(p + 4 * k);
            std::memcpy(out + at, p + 12, n);
            at += n;
            in.resume(p + 12 + n + (n & 1));
            continue;
        }
        if (type != 1 && type != 2) return false;
        if (type == 2) {
            u8 len[8];
            for (u8& l : len) l = static_cast<u8>(in.read(3));
            if (!aligned.make(len, 8)) return false;
        }
        if (!read_lengths(in, main_len, 256) || !read_lengths(in, main_len + 256, kMain - 256) ||
            !read_lengths(in, length_len, kLengths) || !main->make(main_len, kMain) || !lengths->make(length_len, kLengths))
            return false;
        for (const size_t end = at + n; at < end;) {
            int s = in.symbol(*main, 16);
            if (s < 0) return false;
            if (s < 256) {
                out[at++] = static_cast<u8>(s);
                continue;
            }
            s -= 256;
            size_t len = static_cast<size_t>(s & 7) + 2;
            const int slot = s >> 3;
            if (len == 9) {
                int more = in.symbol(*lengths, 16);
                if (more < 0) return false;
                len += static_cast<size_t>(more);
            }
            u32 from;
            if (slot < 3) {
                from = recent[slot];
                recent[slot] = recent[0];
            } else {
                const int extra = slot / 2 - 1;
                u32 base = (2u + (slot & 1)) << extra;
                if (type == 2 && extra >= 3) {
                    base += in.read(extra - 3) << 3;
                    int low = in.symbol(aligned, 7);
                    if (low < 0) return false;
                    base += static_cast<u32>(low);
                } else {
                    base += in.read(extra);
                }
                from = base - 2;
                recent[2] = recent[1];
                recent[1] = recent[0];
            }
            recent[0] = from;
            if (!copy_match(out, at, end, from, len)) return false;
        }
    }
    // Targets of x86 calls are stored as positions in a file of a length that is always taken for this.
    constexpr i32 kFile = 12000000;
    if (size > 10)
        for (size_t i = 0; i < size - 10;) {
            if (out[i] != 0xE8) {
                ++i;
                continue;
            }
            const i32 pos = static_cast<i32>(i), v = static_cast<i32>(le32(out + i + 1));
            if (v >= -pos && v < kFile) {
                const u32 t = static_cast<u32>(v >= 0 ? v - pos : v + kFile);
                for (int k = 0; k < 4; ++k) out[i + 1 + k] = static_cast<u8>(t >> (8 * k));
            }
            i += 5;
        }
    return true;
}

bool xpress(const u8* in_, size_t in_size, u8* out, size_t size) {
    if (in_size < 256) return false;
    u8 len[512];
    for (int i = 0; i < 256; ++i) {
        len[2 * i] = in_[i] & 15;
        len[2 * i + 1] = in_[i] >> 4;
    }
    auto code = std::make_unique<PrefixCode<512, 15, 11>>();
    if (!code->make(len, 512)) return false;
    Bits in(in_ + 256, in_ + in_size);
    // Longer lengths are bytes between the 16-bit units, right after those the decoder has taken so far: always
    // two of them ahead.
    in.fill(32);
    int have = 32;
    auto skip = [&](int n) {
        in.skip(n);
        if ((have -= n) < 16) in.fill(have += 16);
    };
    for (size_t at = 0; at < size;) {
        int n = 0;
        const int s = code->find(in.peek(15), n);
        if (s < 0) return false;
        skip(n);
        if (s < 256) {
            out[at++] = static_cast<u8>(s);
            continue;
        }
        const int extra = s >> 4 & 15;
        size_t length = static_cast<size_t>(s & 15);
        if (length == 15) {
            const u8* b = in.next_byte();
            if (!b) return false;
            length += *b;
            if (*b == 255) {
                const u8 *lo = in.next_byte(), *hi = in.next_byte();
                if (!hi) return false;
                length = static_cast<size_t>(*lo | *hi << 8);
            }
        }
        const u32 from = (1u << extra) | in.peek(extra);
        skip(extra);
        if (!copy_match(out, at, size, from, length + 3)) return false;
    }
    return true;
}

}  // namespace setup
