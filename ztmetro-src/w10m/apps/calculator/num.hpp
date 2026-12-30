// num.hpp: decimal numbers of 46 to 54 digits, of which the calculator shows 32 at most: what people type is kept exactly
// (0.1 + 0.2 is 0.3), and what is rounded (1/3, sin 1) is rounded far behind the last digit that is shown.
// A number is sign * 0.d0 d1 d2 ... * B^e with B = 10^9 and d0 != 0; zero has e = 0 and no digits.
#pragma once
struct Num {
    static constexpr int N = 6;
    static constexpr u32 B = 1000000000;
    bool minus = false, bad = false;  // bad: no number (division by zero, the root of -1); so is all that is made from it
    i32 e = 0;
    u32 d[N] = {};

    Num() = default;
    Num(i64 v) {
        minus = v < 0; u64 u = minus ? 0 - (u64)v : (u64)v; u32 t[3]; int n = 0;
        while (u) t[n++] = (u32)(u % B), u /= B;
        e = n; for (int i = 0; i < n; ++i) d[i] = t[n - 1 - i];
    }
    static Num error() { Num r; r.bad = true; return r; }
    bool zero() const { return !d[0]; }
    Num operator-() const { Num r = *this; if (!zero()) r.minus = !minus; return r; }
    Num abs() const { Num r = *this; r.minus = false; return r; }

    // From n limbs, the first of which may be 0, with the exponent of the first: takes off zeros in front and rounds.
    static Num make(const u32* s, int n, i32 e, bool minus) {
        Num r; while (n && !*s) ++s, --n, --e;
        if (!n) return r;
        for (int i = 0; i < N && i < n; ++i) r.d[i] = s[i];
        r.e = e; r.minus = minus;
        if (n > N && s[N] >= B / 2) {
            int i = N - 1; while (i >= 0 && ++r.d[i] == B) r.d[i--] = 0;
            if (i < 0) { for (i = N - 1; i; --i) r.d[i] = r.d[i - 1]; r.d[0] = 1; ++r.e; }
        }
        if (r.e > 2000 || r.e < -2000) return r.e > 0 ? error() : Num();
        return r;
    }
    static int compare_size(const Num& a, const Num& b) {
        if (a.zero() || b.zero()) return (a.zero() ? 0 : 1) - (b.zero() ? 0 : 1);
        if (a.e != b.e) return a.e < b.e ? -1 : 1;
        for (int i = 0; i < N; ++i) if (a.d[i] != b.d[i]) return a.d[i] < b.d[i] ? -1 : 1;
        return 0;
    }
    friend int compare(const Num& a, const Num& b) {
        if (a.minus != b.minus) return a.minus ? -1 : 1;
        int c = compare_size(a, b); return a.minus ? -c : c;
    }
    friend bool operator<(const Num& a, const Num& b) { return compare(a, b) < 0; }
    friend bool operator==(const Num& a, const Num& b) { return compare(a, b) == 0; }

    friend Num operator+(const Num& a, const Num& b) {
        if (a.bad || b.bad) return error();
        if (a.zero()) return b;
        if (b.zero()) return a;
        const Num &x = compare_size(a, b) >= 0 ? a : b, &y = &x == &a ? b : a;
        constexpr int W = 2 * N + 2; int shift = x.e - y.e; if (shift > N + 1) return x;
        u32 t[W + 1] = {}; for (int i = 0; i < N; ++i) t[i + 1] = x.d[i];
        if (x.minus == y.minus) {
            for (int i = 0; i < N; ++i) t[i + 1 + shift] += y.d[i];
            for (int i = W; i; --i) if (t[i] >= B) t[i] -= B, ++t[i - 1];
        } else {
            i64 borrow = 0;
            for (int i = W; i; --i) {
                int k = i - 1 - shift; i64 v = (i64)t[i] - borrow - (k >= 0 && k < N ? y.d[k] : 0);
                borrow = v < 0; t[i] = (u32)(v + (borrow ? B : 0));
            }
        }
        return make(t, W + 1, x.e + 1, x.minus);
    }
    friend Num operator-(const Num& a, const Num& b) { return a + -b; }
    friend Num operator*(const Num& a, const Num& b) {
        if (a.bad || b.bad) return error();
        if (a.zero() || b.zero()) return Num();
        u32 t[2 * N] = {};
        for (int i = N; i--;) {
            u64 c = 0;
            for (int j = N; j--;) { c += (u64)a.d[i] * b.d[j] + t[i + j + 1]; t[i + j + 1] = (u32)(c % B); c /= B; }
            t[i] = (u32)c;
        }
        return make(t, 2 * N, a.e + b.e, a.minus != b.minus);
    }
    friend Num operator/(const Num& a, const Num& b) {
        if (a.bad || b.bad || b.zero()) return error();
        if (a.zero()) return Num();
        // Long division, limb by limb. Both are made larger by the same factor so that the first limb of b is at least B/2:
        // then a quotient limb guessed from the first two is at most 2 too large.
        u64 f = B / (b.d[0] + 1ull); u32 u[2 * N + 3] = {}, v[N]; u64 c = 0;
        for (int i = N; i--;) { c += a.d[i] * f; u[i + 1] = (u32)(c % B); c /= B; }
        u[0] = (u32)c; c = 0;
        for (int i = N; i--;) { c += b.d[i] * f; v[i] = (u32)(c % B); c /= B; }
        u32 q[N + 2];
        for (int j = 0; j < N + 2; ++j) {
            u64 two = u[j] * (u64)B + u[j + 1], g = two / v[0], r = two % v[0];
            while (g >= B || g * v[1] > r * B + u[j + 2]) { --g; r += v[0]; if (r >= B) break; }
            i64 borrow = 0; u64 carry = 0;
            for (int i = N; i--;) {
                carry += g * v[i]; i64 w = (i64)u[j + 1 + i] - (i64)(carry % B) - borrow; carry /= B;
                borrow = w < 0; u[j + 1 + i] = (u32)(w + (borrow ? B : 0));
            }
            i64 w = (i64)u[j] - (i64)carry - borrow; u[j] = 0;
            if (w < 0) { --g; u64 k = 0; for (int i = N; i--;) { k += (u64)u[j + 1 + i] + v[i]; u[j + 1 + i] = (u32)(k % B); k /= B; } }
            q[j] = (u32)g;
        }
        return make(q, N + 2, a.e - b.e + 1, a.minus != b.minus);
    }
    Num whole() const {  // without what is behind the point
        Num r = *this; if (e <= 0) return bad ? error() : Num();
        for (int i = e; i < N; ++i) r.d[i] = 0;
        return r;
    }
    bool integer() const { return !bad && whole() == *this; }
    int small() const { return e <= 0 ? 0 : e == 1 ? (minus ? -(int)d[0] : (int)d[0]) : (minus ? -2147483647 : 2147483647); }  // of an integer
    // The exponent of the first digit, in powers of ten: 0 for 1 to 9.99, -1 for 0.1.
    int ten() const { int k = 0; for (u32 x = d[0]; x >= 10; x /= 10) ++k; return (e - 1) * 9 + k; }
    static Num power_of_ten(int k) { int m = k >= 0 ? k / 9 : -((8 - k) / 9); u32 p = 1; for (int i = k - 9 * m; i--;) p *= 10; Num r((i64)p); r.e += m; return r; }
    Num rounded(int digits) const {  // to so many digits, a half away from zero
        if (bad || zero()) return *this;
        int last = (e * 9 - 1) - (ten() - digits + 1);  // where the last digit stands, counted from the first of d[0]
        if (last >= 9 * N - 1) return *this;
        Num half = power_of_ten(ten() - digits + 1) * Num(5) / Num(10), r = abs() + half;
        last = (r.e * 9 - 1) - (ten() - digits + 1);
        u32 t[N]; for (int i = 0; i < N; ++i) {
            int keep = last + 1 - 9 * i; u32 p = 1; for (int k = keep; k < 9 && k >= 0; ++k) p *= 10;
            t[i] = keep <= 0 ? 0 : keep >= 9 ? r.d[i] : r.d[i] / p * p;
        }
        return make(t, N, r.e, minus);
    }
};

// ---- functions; radians ----
inline Num parse(const char* s) {  // [-]digits[.digits][e[-]digits]
    bool minus = *s == '-'; if (minus) ++s;
    Num r; int behind = 0; bool point = false; int x = 0;
    // whole limbs, so that nothing is rounded on the way
    for (; (*s >= '0' && *s <= '9') || *s == '.'; ++s) { if (*s == '.') { point = true; continue; } r = r * Num(10) + Num(*s - '0'); if (point) ++behind; }
    if (*s == 'e') { ++s; bool m = *s == '-'; if (*s == '-' || *s == '+') ++s; while (*s >= '0' && *s <= '9') { x = x * 10 + (*s++ - '0'); if (x > 99999) x = 99999; } if (m) x = -x; }
    x -= behind; if (x > 17000 || x < -17000) return x > 0 && !r.zero() ? Num::error() : Num();
    r = r * Num::power_of_ten(x); return minus ? -r : r;
}
inline const Num& pi() { static Num v = parse("3.14159265358979323846264338327950288419716939937510582"); return v; }
inline const Num& ln10() { static Num v = parse("2.30258509299404568401799145468436420760110148862877298"); return v; }
inline bool tiny(const Num& term, const Num& sum) { return term.zero() || (!sum.zero() && term.e < sum.e - Num::N); }

inline Num root2(const Num& x) {
    if (x.bad || x.minus) return Num::error();
    if (x.zero()) return x;
    // Newton, from a power of ten near it; the last step makes squares come out whole.
    Num y = Num::power_of_ten(x.ten() / 2) * Num(2), half = parse("0.5");
    for (int i = 0; i < 40; ++i) { Num z = (y + x / y) * half; if (Num::compare_size(z - y, z * Num::power_of_ten(-47)) <= 0) { y = z; break; } y = z; }
    Num r = y.rounded(40); return r * r == x ? r : y;
}
inline Num exp(const Num& x) {
    if (x.bad) return x;
    if (x.e > 1) return x.minus ? Num() : Num::error();
    // x = k ln 10 + r, and e^r = (e^(r / 256))^256
    Num t = x / ln10(); int k = (t + (x.minus ? parse("-0.5") : parse("0.5"))).whole().small();
    if (k > 17000 || k < -17000) return k > 0 ? Num::error() : Num();
    Num r = (x - Num(k) * ln10()) / Num(256), s(1), p(1);
    for (int i = 1; i < 60; ++i) { p = p * r / Num(i); if (tiny(p, s)) break; s = s + p; }
    for (int i = 0; i < 8; ++i) s = s * s;
    return s * Num::power_of_ten(k);
}
inline Num ln(const Num& x) {
    if (x.bad || x.minus || x.zero()) return Num::error();
    // x = 10^k m; m near 1 by three square roots; then 2 atanh((m - 1) / (m + 1))
    int k = x.ten(); Num m = x * Num::power_of_ten(-k); if (parse("3.2") < m) m = m / Num(10), ++k;
    int f = 2; for (int i = 0; i < 3; ++i) m = root2(m), f *= 2;
    Num t = (m - Num(1)) / (m + Num(1)), q = t * t, s = t, p = t;
    for (int i = 3; i < 200; i += 2) { p = p * q; Num a = p / Num(i); if (tiny(a, s)) break; s = s + a; }
    return s * Num(f) + Num(k) * ln10();
}
inline Num log10(const Num& x) { if (!x.bad && !x.minus && !x.zero() && x == Num::power_of_ten(x.ten())) return Num(x.ten()); return ln(x) / ln10(); }
// sine and cosine of an angle from 0 to pi/4
inline void turn(const Num& x, Num& sine, Num& cosine) {
    Num q = x * x, p(1), s, c(1); s = x; p = x;
    for (int i = 2; i < 80; i += 2) { p = -(p * q) / Num(i * (i + 1)); if (tiny(p, s)) break; s = s + p; }
    p = Num(1); for (int i = 2; i < 80; i += 2) { p = -(p * q) / Num(i * (i - 1)); if (tiny(p, c)) break; c = c + p; }
    sine = s; cosine = c;
}
// around: what a full turn is in the unit of x (360, 400, or 2 pi). The turn is reduced in that unit, so that the sine of 180
// degrees is 0 and that of 30 degrees 0.5.
inline bool sincos(const Num& x, const Num& around, Num& sine, Num& cosine) {
    if (x.bad || x.e > 3) return false;  // an angle beyond 10^27 says nothing any more
    Num a = x.abs(), eighth = around / Num(8), n = (a / around).whole(); a = a - n * around; if (a.minus) a = a + around;
    int k = 0; Num two = eighth + eighth; while (!(a < two) && k < 4) a = a - two, ++k;  // quarters
    bool other = eighth < a; if (other) a = two - a;
    turn(a * Num(2) * pi() / around, sine, cosine);
    sine = sine.rounded(42); cosine = cosine.rounded(42);
    if (other) { Num t = sine; sine = cosine; cosine = t; }
    if (k & 1) { Num t = sine; sine = cosine; cosine = -t; }
    if (k & 2) sine = -sine, cosine = -cosine;
    if (x.minus) sine = -sine;
    Num least = Num::power_of_ten(-38); if (sine.abs() < least) sine = Num(); if (cosine.abs() < least) cosine = Num();
    return true;
}
inline Num atan(const Num& x) {
    if (x.bad) return x;
    Num t = x; int f = 1; for (int i = 0; i < 4; ++i) t = t / (Num(1) + root2(Num(1) + t * t)), f *= 2;
    Num q = t * t, s = t, p = t;
    for (int i = 3; i < 200; i += 2) { p = -(p * q); Num a = p / Num(i); if (tiny(a, s)) break; s = s + a; }
    return s * Num(f);
}
inline Num asin(const Num& x) {
    Num one(1); if (x.bad || one < x.abs()) return Num::error();
    if (x.abs() == one) return x.minus ? -(pi() / Num(2)) : pi() / Num(2);
    return atan(x / root2((one - x) * (one + x)));
}
inline Num acos(const Num& x) { Num a = asin(x); return a.bad ? a : pi() / Num(2) - a; }
inline Num power(const Num& x, const Num& y) {
    if (x.bad || y.bad) return Num::error();
    if (y.zero()) return Num(1);
    if (x.zero()) return y.minus ? Num::error() : Num();
    if (y.integer() && y.e <= 1) {
        u32 n = y.d[0]; Num r(1), p = x;
        if ((double)n * max(x.ten() < 0 ? -x.ten() : x.ten() + 1, 1) < 18000.0 || x.abs() == Num(1)) {
            if (x.abs() == Num(1)) return x.minus && (n & 1) ? x : Num(1);
            for (; n; n >>= 1, p = n ? p * p : p) if (n & 1) r = r * p;
            return y.minus ? Num(1) / r : r;
        }
    }
    if (x.minus) {
        if (!y.integer()) return Num::error();
        Num r = exp(y * ln(-x)), h = y / Num(2); return h.integer() ? r : -r;
    }
    return exp(y * ln(x));
}
inline Num nth_root(const Num& x, const Num& n) {  // the odd root of a negative number is one; whole results come out whole
    if (x.bad || n.bad || n.zero()) return Num::error();
    if (x.zero()) return n.minus ? Num::error() : x;
    bool odd = n.integer() && !(n / Num(2)).integer(); if (x.minus && !odd) return Num::error();
    Num r = exp(ln(x.abs()) / n), near = r.rounded(38);
    if (n.integer() && power(near, n) == x.abs()) r = near;
    return x.minus ? -r : r;
}
inline Num factorial(const Num& x) {
    if (!x.integer() || x.minus || x.small() > 3248) return Num::error();
    Num r(1); for (int i = 2; i <= x.small(); ++i) r = r * Num(i);
    return r;
}
inline Num modulo(const Num& a, const Num& b) {  // the remainder has the sign of a
    if (a.bad || b.bad || b.zero()) return Num::error();
    if (Num::compare_size(a, b) < 0) return a;
    Num q = (a / b).whole(); if (q.e > 4) return Num::error();  // it would have no right digit
    Num r = a - q * b; if (!r.zero() && r.minus != a.minus) r = r + (a.minus ? -b.abs() : b.abs());
    return r;
}

// The number as text with at most so many digits. Exponents only where it would not fit otherwise, or where they are asked for;
// a number of up to six zeros behind the point rather gives up digits at its end.
inline int print(const Num& x, char* out, int digits, bool exponent = false) {
    char* o = out; if (x.bad) { *o = 0; return 0; }
    Num r = x.rounded(digits); if (!exponent && !r.zero() && r.ten() < 0 && r.ten() >= -7) r = x.rounded(digits + 1 + r.ten());
    if (r.zero()) { *o++ = '0'; *o = 0; return 1; }
    char s[9 * Num::N + 1]; int n = 0;
    for (int i = 0; i < Num::N; ++i) { u32 v = r.d[i]; for (int k = 8; k >= 0; --k) s[9 * i + k] = (char)('0' + v % 10), v /= 10; }
    int from = 0; while (s[from] == '0') ++from;
    n = 9 * Num::N; while (s[n - 1] == '0') --n;
    const char* d = s + from; int count = n - from, t = r.ten(); if (r.minus) *o++ = '-';
    if (!exponent && t < digits && t >= 0) {
        for (int i = 0; i <= t; ++i) *o++ = i < count ? d[i] : '0';
        if (count > t + 1) { *o++ = '.'; for (int i = t + 1; i < count; ++i) *o++ = d[i]; }
    } else if (!exponent && t < 0 && -t + count <= digits + 1) {
        *o++ = '0'; *o++ = '.'; for (int i = 1; i < -t; ++i) *o++ = '0';
        for (int i = 0; i < count; ++i) *o++ = d[i];
    } else {
        *o++ = d[0]; if (count > 1) { *o++ = '.'; for (int i = 1; i < count; ++i) *o++ = d[i]; }
        *o++ = 'e'; *o++ = t < 0 ? '-' : '+'; if (t < 0) t = -t; char b[8]; int k = 0; do b[k++] = (char)('0' + t % 10); while (t /= 10);
        while (k) *o++ = b[--k];
    }
    *o = 0; return (int)(o - out);
}
