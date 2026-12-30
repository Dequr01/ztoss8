// picture.hpp on this computer: each turn, mirrored and not, against the plain rule; the colours; how long it takes.
#include <chrono>
#include <cstdio>
#include <vector>
#define IMPORT extern "C"
#include "base_host.hpp"
#include "../picture.hpp"

int main() {
    int bad = 0;
    for (auto [w, h] : {std::pair{70, 36}, {64, 32}, {2, 2}, {98, 130}}) {
        const int lr = w + 6, cr = w + 10;
        std::vector<u8> l(lr * h, 7), c(cr * h / 2, 9);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) l[y * lr + x] = (u8)(16 + (x * 7 + y * 13) % 220);
        for (int y = 0; y < h / 2; ++y) for (int x = 0; x < w; ++x) c[y * cr + x] = (u8)(16 + (x * 5 + y * 3) % 225);
        for (int turn : {0, 90, 180, 270}) for (bool mirrored : {false, true}) for (bool half : {false, true}) {
            Pixels to; convert({l.data(), c.data(), lr, cr, w, h}, turn, mirrored, half, to);
            const int pw = half ? w / 2 : w, ph = half ? h / 2 : h, W = turn % 180 ? ph : pw, H = turn % 180 ? pw : ph;
            if (to.width != W || to.height != H || (int)to.p.n != W * H) { ++bad; continue; }
            for (int Y = 0; Y < H; ++Y) for (int X = 0; X < W; ++X) {
                // Which pixel of the picture lies here: unmirrored, then turned back.
                const int mx = mirrored ? W - 1 - X : X;
                const int x = turn == 0 ? mx : turn == 90 ? Y : turn == 180 ? pw - 1 - mx : pw - 1 - Y, y = turn == 0 ? Y : turn == 90 ? ph - 1 - mx : turn == 180 ? ph - 1 - Y : mx;
                const u8* cc = &c[(half ? y : y / 2) * cr + (half ? 2 * x : x & ~1)];
                const int light = half ? (l[2 * y * lr + 2 * x] + l[2 * y * lr + 2 * x + 1] + l[(2 * y + 1) * lr + 2 * x] + l[(2 * y + 1) * lr + 2 * x + 1] + 2) >> 2 : l[y * lr + x];
                bad += to.p[(u32)(Y * W + X)] != bgra(light, cc[0], cc[1]);
            }
        }
    }
    std::printf("%d wrong pixels\n", bad);
    struct { const char* name; int y, u, v; u32 want; } colours[] = {{"black", 16, 128, 128, 0xFF000000}, {"white", 235, 128, 128, 0xFFFFFFFF}, {"red", 81, 90, 240, 0xFFFF0000}, {"green", 145, 54, 34, 0xFF00FF00}, {"blue", 41, 240, 110, 0xFF0000FF}};
    for (auto& k : colours) { u32 is = bgra(k.y, k.u, k.v); int off = 0; for (int s = 0; s < 24; s += 8) off = max(off, abs(int(is >> s & 255) - int(k.want >> s & 255))); std::printf("%s %08x%s\n", k.name, is, off > 2 ? "  WRONG" : ""); bad += off > 2; }
    std::vector<u8> l(1920 * 1440, 100), c(1920 * 720, 90); Pixels to;
    for (bool half : {true, false}) {
        auto t = std::chrono::steady_clock::now();
        for (int i = 0; i < 50; ++i) convert({l.data(), c.data(), 1920, 1920, 1920, 1440}, 90, false, half, to);
        std::printf("%s of 1920 x 1440: %.1f ms\n", half ? "live" : "photo", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count() / 50);
    }
    return bad != 0;
}
