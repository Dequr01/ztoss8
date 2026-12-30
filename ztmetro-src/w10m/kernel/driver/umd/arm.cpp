// What the compiler leaves to the C++ runtime on ARM32 only (runtime.cpp has the rest). In a file of its own, because
// runtime.cpp is in other drivers too, whose checksums it must not change.
extern "C" {
// Windows' way to divide: r0 is the divisor, r1 the dividend; the quotient comes back in r0, the remainder in r1. The
// compiler has checked for a divisor of nought before the call.
__attribute__((naked)) void __rt_udiv() {
    asm(".arch_extension idiv\n"
        "udiv r2, r1, r0\n"
        "mls r1, r2, r0, r1\n"
        "mov r0, r2\n"
        "bx lr\n");
}
}
