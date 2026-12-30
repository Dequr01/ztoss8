// ARM32: the checksum instructions of ARMv8, which Windows says are there. Programs that ask have them in Thumb code. All six
// against the same in plain C.
// link: kernelbase.dll
// cpu: cortex-a53
#include "arm32.h"
IMPORT int IsProcessorFeaturePresent(u32);

static u32 plain(u32 polynomial, u32 c, u32 v, u32 bits) {
    c ^= bits == 32 ? v : v & ((1u << bits) - 1);
    while (bits--) c = c >> 1 ^ (c & 1 ? polynomial : 0);
    return c;
}

void start(void) {
    say("said to be there: %d\n", IsProcessorFeaturePresent(31));
    u32 a = ~0u, b = ~0u;
    for (const char* p = "123456789"; *p; ++p) a = __builtin_arm_crc32b(a, (u8)*p), b = __builtin_arm_crc32cb(b, (u8)*p);
    say("crc32 %x, crc32c %x\n", ~a, ~b);
    u32 wrong[6] = {0}, c = 1, v = 0x12345678;
    for (int i = 0; i < 1000; ++i) {
        c = c * 1664525 + 1013904223, v = v * 22695477 + 1;  // the unused bits of v are not zero
        wrong[0] += __builtin_arm_crc32b(c, v) != plain(0xEDB88320, c, v, 8);
        wrong[1] += __builtin_arm_crc32h(c, v) != plain(0xEDB88320, c, v, 16);
        wrong[2] += __builtin_arm_crc32w(c, v) != plain(0xEDB88320, c, v, 32);
        wrong[3] += __builtin_arm_crc32cb(c, v) != plain(0x82F63B78, c, v, 8);
        wrong[4] += __builtin_arm_crc32ch(c, v) != plain(0x82F63B78, c, v, 16);
        wrong[5] += __builtin_arm_crc32cw(c, v) != plain(0x82F63B78, c, v, 32);
    }
    say("of 1000: b %d, h %d, w %d, cb %d, ch %d, cw %d wrong\n", wrong[0], wrong[1], wrong[2], wrong[3], wrong[4], wrong[5]);
    ExitProcess(0);
}
