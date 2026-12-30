#include <algorithm>
#include <cstring>

#include "codec.hpp"

namespace setup {

static u32 turn(u32 v, int n) { return v << n | v >> (32 - n); }

void Sha1Sum::block(const u8* p) {
    u32 w[80];
    for (int i = 0; i < 16; ++i) w[i] = __builtin_bswap32(le32(p + 4 * i));
    for (int i = 16; i < 80; ++i) w[i] = turn(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    u32 a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4];
    auto step = [&](int i, u32 f, u32 k) {
        u32 t = turn(a, 5) + f + e + k + w[i];
        e = d, d = c, c = turn(b, 30), b = a, a = t;
    };
    int i = 0;
    for (; i < 20; ++i) step(i, (b & c) | (~b & d), 0x5A827999);
    for (; i < 40; ++i) step(i, b ^ c ^ d, 0x6ED9EBA1);
    for (; i < 60; ++i) step(i, (b & c) | (b & d) | (c & d), 0x8F1BBCDC);
    for (; i < 80; ++i) step(i, b ^ c ^ d, 0xCA62C1D6);
    h_[0] += a, h_[1] += b, h_[2] += c, h_[3] += d, h_[4] += e;
}

void Sha1Sum::add(const void* data, size_t n) {
    auto* p = static_cast<const u8*>(data);
    total_ += n;
    if (have_) {
        size_t k = std::min(n, 64 - have_);
        std::memcpy(rest_ + have_, p, k);
        have_ += k, p += k, n -= k;
        if (have_ < 64) return;
        block(rest_);
        have_ = 0;
    }
    for (; n >= 64; p += 64, n -= 64) block(p);
    std::memcpy(rest_, p, n);
    have_ = n;
}

Sha1 Sha1Sum::done() {
    const u64 bits = total_ * 8;
    const u8 mark = 0x80, zero[64] = {};
    add(&mark, 1);
    add(zero, (120 - have_) % 64);
    u8 len[8];
    for (int i = 0; i < 8; ++i) len[i] = static_cast<u8>(bits >> (56 - 8 * i));
    add(len, 8);
    Sha1 r;
    for (int i = 0; i < 20; ++i) r.b[i] = static_cast<u8>(h_[i / 4] >> (24 - 8 * (i % 4)));
    return r;
}

}  // namespace setup
