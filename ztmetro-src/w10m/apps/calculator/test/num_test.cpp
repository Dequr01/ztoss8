// num_test: the arithmetic of num.hpp on the computer that builds it; reads "op a [b]" and prints the result (num_test.py).
#include <cstdio>
#include <cstring>
typedef unsigned int u32; typedef unsigned long long u64; typedef int i32; typedef long long i64;
template <typename T> T max(T a, T b) { return a < b ? b : a; }
#include "../num.hpp"
int main() {
    char op[16], a[200], b[200], o[200], line[600];
    while (fgets(line, sizeof line, stdin)) {
        int n = sscanf(line, "%15s %199s %199s", op, a, b); if (n < 2) continue;
        Num x = parse(a), y = n > 2 ? parse(b) : Num(), r, s, c; auto is = [&](const char* t) { return !strcmp(op, t); }; int digits = 36;
        if (is("add")) r = x + y; else if (is("sub")) r = x - y; else if (is("mul")) r = x * y; else if (is("div")) r = x / y;
        else if (is("mod")) r = modulo(x, y); else if (is("sqrt")) r = root2(x); else if (is("exp")) r = exp(x); else if (is("ln")) r = ln(x);
        else if (is("log")) r = log10(x); else if (is("pow")) r = power(x, y); else if (is("root")) r = nth_root(x, y); else if (is("fact")) r = factorial(x);
        else if (is("sin")) { r = sincos(x, pi() * Num(2), s, c) ? s : Num::error(); } else if (is("cos")) { r = sincos(x, pi() * Num(2), s, c) ? c : Num::error(); }
        else if (is("sind")) { r = sincos(x, Num(360), s, c) ? s : Num::error(); } else if (is("cosd")) { r = sincos(x, Num(360), s, c) ? c : Num::error(); }
        else if (is("atan")) r = atan(x); else if (is("asin")) r = asin(x); else if (is("acos")) r = acos(x);
        else if (is("show16")) r = x, digits = 16; else if (is("show32")) r = x, digits = 32;
        if (r.bad) puts("error"); else { print(r, o, digits, digits == 36); puts(o); }
    }
}
