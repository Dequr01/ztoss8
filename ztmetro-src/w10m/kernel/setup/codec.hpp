// The three compression formats of Windows images. Each takes one chunk, which stands on its own, and
// returns whether it was whole: `out_size` is what has to come out.
#pragma once
#include <cstddef>
#include <cstdint>

namespace setup {

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i32 = int32_t;

bool xpress(const u8* in, size_t in_size, u8* out, size_t out_size);
bool lzx(const u8* in, size_t in_size, u8* out, size_t out_size);
bool lzms(const u8* in, size_t in_size, u8* out, size_t out_size);

struct Sha1 {
    u8 b[20];
    bool operator==(const Sha1& o) const { return __builtin_memcmp(b, o.b, 20) == 0; }
};
class Sha1Sum {
public:
    void add(const void* data, size_t n);
    Sha1 done();

private:
    void block(const u8* p);
    u32 h_[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    u8 rest_[64];
    size_t have_ = 0;
    u64 total_ = 0;
};

inline u16 le16(const u8* p) { return static_cast<u16>(p[0] | p[1] << 8); }
inline u32 le32(const u8* p) { return u32(p[0]) | u32(p[1]) << 8 | u32(p[2]) << 16 | u32(p[3]) << 24; }
inline u64 le64(const u8* p) { return le32(p) | u64(le32(p + 4)) << 32; }

// A canonical prefix code: shorter codes first, among those of one length by symbol.
template <int kMaxSyms, int kMaxLen, int kFast>
class PrefixCode {
public:
    // False if the lengths make no code. One without any symbol is fine as long as it is not used.
    bool make(const u8* len, int syms) {
        u32 count[kMaxLen + 2] = {};
        for (int s = 0; s < syms; ++s) ++count[len[s]];
        count[0] = 0;
        u32 code = 0, index = 0;
        used_ = 0;
        for (int l = 1; l <= kMaxLen; ++l) {
            first_[l] = index;
            code = (code + count[l - 1]) << 1;
            if (count[l] && code + count[l] > (1u << l)) return false;
            base_[l] = code;
            limit_[l] = u64(code + count[l]) << (kMaxLen - l);  // codes below this are this long or shorter
            index += count[l];
        }
        used_ = index;
        u32 at[kMaxLen + 1];
        for (int l = 1; l <= kMaxLen; ++l) at[l] = first_[l];
        for (int s = 0; s < syms; ++s)
            if (len[s]) sorted_[at[len[s]]++] = static_cast<u16>(s);
        for (u32& f : fast_) f = 0;
        for (int l = 1; l <= kFast; ++l)
            for (u32 i = 0; i < count[l]; ++i) {
                u32 from = (base_[l] + i) << (kFast - l);
                for (u32 k = 0; k < (1u << (kFast - l)); ++k) fast_[from + k] = u32(sorted_[first_[l] + i]) << 8 | l;
            }
        return true;
    }

    // peek: the next kMaxLen bits. Returns the symbol, its length in `len`, or -1.
    int find(u32 peek, int& len) const {
        u32 f = fast_[peek >> (kMaxLen - kFast)];
        if (f) {
            len = f & 0xFF;
            return static_cast<int>(f >> 8);
        }
        for (int l = kFast + 1; l <= kMaxLen; ++l) {
            if (peek >= limit_[l] || limit_[l] == 0) continue;
            u32 i = (peek >> (kMaxLen - l)) - base_[l];
            if (first_[l] + i >= used_) return -1;
            len = l;
            return sorted_[first_[l] + i];
        }
        return -1;
    }

private:
    u32 fast_[1 << kFast];
    u16 sorted_[kMaxSyms];
    u32 first_[kMaxLen + 1], base_[kMaxLen + 1];
    u64 limit_[kMaxLen + 1];
    u32 used_ = 0;
};

}  // namespace setup
