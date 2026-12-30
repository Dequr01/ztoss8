// note(): a line in the kernel's log ("[debug] ..."), for the graphics tests, whose programs have no console.
// It is the debugger service that DbgPrint ends in (brk #0xF002 with x16 = 1), called directly: ntdll's DbgPrint asks
// NtQueryDebugFilterState first, which says no. %s a string, %d %x 32 bits, %p 64 bits (hexadecimal).
#pragma once

static void note(const char* f, ...) {
    char b[512];
    u32 n = 0;
    __builtin_va_list a;
    __builtin_va_start(a, f);
    for (; *f && n < sizeof b - 40; ++f) {
        if (*f != '%') { b[n++] = *f; continue; }
        char t[24];
        int i = 0;
        switch (*++f) {
            case 's': for (const char* s = __builtin_va_arg(a, const char*); s && *s && n < sizeof b - 40;) b[n++] = *s++; break;
            case 'd': {
                i32 v = __builtin_va_arg(a, i32);
                u32 m = v < 0 ? 0u - (u32)v : (u32)v;
                if (v < 0) b[n++] = '-';
                do t[i++] = (char)('0' + m % 10); while (m /= 10);
                while (i) b[n++] = t[--i];
                break;
            }
            default: {
                u64 v = *f == 'p' ? __builtin_va_arg(a, u64) : __builtin_va_arg(a, u32);
                do t[i++] = "0123456789abcdef"[v & 15]; while (v >>= 4);
                while (i) b[n++] = t[--i];
            }
        }
    }
    __builtin_va_end(a);
    register const char* x0 __asm__("x0") = b;
    register u64 x1 __asm__("x1") = n;
    register u64 x16 __asm__("x16") = 1;
    // The kernel goes on 8 bytes further: past the brk and the instruction after it, as after Windows' own.
    __asm__ volatile("brk #0xf002\n\tnop" : "+r"(x0) : "r"(x1), "r"(x16) : "memory");
}
