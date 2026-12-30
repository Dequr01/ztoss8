// picture.hpp: from the camera's NV12 to the BGRA of Windows' pictures, turned and scaled on the way.
#pragma once
#include "base.hpp"

// NV12 with rows of any length: a plane of light, and one of colour at half the size with U and V in turn. The values are
// those of BT.601 in the limited range: light from 16 to 235.
struct Nv12 { const u8 *light, *colour; int light_row, colour_row, width, height; };

struct Pixels {
    List<u32> p; int width = 0, height = 0;
    void size(int w, int h) { width = w, height = h; u32 n = (u32)(w * h); p.reserve(n); p.n = n; }
};
inline u32 bgra(int y, int u, int v) {
    auto byte = [](int x) { return (u32)(x < 0 ? 0 : x > 255 << 8 ? 255 : x >> 8); };
    int l = 298 * (y - 16) + 128; u -= 128, v -= 128;
    return 0xFF000000 | byte(l + 409 * v) << 16 | byte(l - 100 * u - 208 * v) << 8 | byte(l + 516 * u);
}
// Turned by `turn` degrees clockwise: 0, 90, 180 or 270; then its left and right changed if `mirrored`. `half`: one pixel
// for each four, whose light is their mean, as many as there are samples of colour.
inline void convert(const Nv12& from, int turn, bool mirrored, bool half, Pixels& to) {
    const int w = half ? from.width / 2 : from.width, h = half ? from.height / 2 : from.height; const bool lies = turn == 90 || turn == 270;
    to.size(lies ? h : w, lies ? w : h);
    // Where the pixel at x, y goes: first + x * along + y * down.
    const int W = to.width; int first, along, down;
    switch (turn) {
        case 90: first = W - 1, along = W, down = -1; break;
        case 180: first = W * to.height - 1, along = -1, down = -W; break;
        case 270: first = W * (to.height - 1), along = -W, down = 1; break;
        default: first = 0, along = 1, down = W;
    }
    if (mirrored) { int row = first / W; first = row * W + W - 1 - first % W; if (lies) down = -down; else along = -along; }
    // In squares, as neighbours of one picture lie far apart in the other.
    constexpr int kSquare = 32;
    for (int y0 = 0; y0 < h; y0 += kSquare)
        for (int x0 = 0; x0 < w; x0 += kSquare)
            for (int y = y0; y < min(y0 + kSquare, h); ++y) {
                const u8* l = from.light + (half ? 2 * y : y) * from.light_row; const u8* c = from.colour + (half ? y : y / 2) * from.colour_row;
                u32* t = to.p.p + first + y * down + x0 * along;
                for (int x = x0; x < min(x0 + kSquare, w); ++x, t += along)
                    *t = half ? bgra((l[2 * x] + l[2 * x + 1] + l[2 * x + from.light_row] + l[2 * x + 1 + from.light_row] + 2) >> 2, c[2 * x], c[2 * x + 1]) : bgra(l[x], c[x & ~1], c[x | 1]);
            }
}
