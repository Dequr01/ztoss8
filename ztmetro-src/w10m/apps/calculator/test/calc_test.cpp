// calc_test: the key logic on the computer that builds it, with a stand-in for Windows' strings. Each case: the keys, what is
// shown, and the line above it. Every case also goes through pack() and unpack() after each key.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#define IMPORT extern "C"
#include "base_host.hpp"
static bool zh = false;
inline const char16_t* tr(const char16_t* en, const char16_t* z) { return zh ? z : en; }
#include "../calc.hpp"
static void out(const Text& t) { for (u32 i = 0; i < t.size(); ++i) { u32 c = t[i]; if (c < 0x80) putchar((int)c); else if (c < 0x800) putchar((int)(0xC0 | c >> 6)), putchar((int)(0x80 | (c & 63))); else putchar((int)(0xE0 | c >> 12)), putchar((int)(0x80 | (c >> 6 & 63))), putchar((int)(0x80 | (c & 63))); } }
struct Case { bool scientific; const char16_t *keys, *shown, *line; };
static const Case cases[] = {
    {0, u"0 . 1 + 0 . 2 =", u"0.3", u"0.1 + 0.2 ="}, {0, u"2 + 3 * 4 =", u"20", u"2 + 3 × 4 ="}, {1, u"2 + 3 * 4 =", u"14", u"2 + 3 × 4 ="},
    {0, u"1 / 3 * 3 =", u"1", u"1 ÷ 3 × 3 ="}, {0, u"5 + 3 = =", u"11", u"8 + 3 ="}, {0, u"5 + =", u"10", u"5 + 5 ="}, {0, u"5 + 3 = 1 0 =", u"13", u"10 + 3 ="},
    {0, u"1 0 0 + 1 0 % =", u"110", u"100 + 10 ="}, {0, u"2 0 0 * 5 % =", u"10", u"200 × 0.05 ="}, {0, u"5 0 %", u"0.5", u"0.5"}, {0, u"7 / 0 =", u"Cannot divide by zero", u"7 ÷ 0 ="}, {0, u"0 / 0 =", u"Result is undefined", u"0 ÷ 0 ="},
    {0, u"7 / 0 = 5", u"5", u""}, {0, u"1 2 3 4 5 6 7 . 8", u"1,234,567.8", u""}, {0, u"0 0 7", u"7", u""}, {0, u". 5", u"0.5", u""}, {0, u"1 . . 5", u"1.5", u""}, {0, u"5 neg", u"-5", u""}, {0, u"5 neg + 3 =", u"-2", u"-5 + 3 ="},
    {0, u"1 2 3 rub", u"12", u""}, {0, u"1 rub", u"0", u""}, {0, u"5 neg rub", u"0", u""}, {0, u"5 + 3 CE 4 =", u"9", u"5 + 4 ="}, {0, u"5 + 3 C", u"0", u""}, {0, u"5 + - 3 =", u"2", u"5 − 3 ="}, {0, u"5 * + 3 =", u"8", u"5 + 3 ="},
    {0, u"9 sqrt", u"3", u"√(9)"}, {0, u"2 sqrt sqr", u"2", u"sqr(√(2))"}, {0, u"4 inv", u"0.25", u"1/(4)"}, {0, u"0 inv", u"Cannot divide by zero", u"1/(0)"}, {0, u"1 neg sqrt", u"Invalid input", u"√(-1)"}, {0, u"5 + 9 sqrt =", u"8", u"5 + √(9) ="},
    {0, u"9 9 9 9 9 9 9 9 9 9 9 9 9 9 9 9 9 9", u"9,999,999,999,999,999", u""}, {0, u"9 9 9 9 9 9 9 9 9 9 9 9 9 9 9 9 + 1 =", u"1e+16", u"9999999999999999 + 1 ="}, {0, u"1 / 7 =", u"0.1428571428571429", u"1 ÷ 7 ="},
    {0, u"5 MS C 3 + MR =", u"8", u"3 + 5 ="}, {0, u"5 MS 2 M+ MR", u"7", u""}, {0, u"5 MS 2 M- C MR", u"3", u""}, {0, u"5 + MR", u"5", u"5 + "}, {0, u"5 MS + MR * 2 =", u"20", u"5 + 5 × 2 ="},
    {1, u"( 2 + 3 ) * 4 =", u"20", u"(2 + 3) × 4 ="}, {1, u"2 ( 3 + 4 ) =", u"14", u"2 × (3 + 4) ="}, {1, u"( 2 + 3 * ( 4 - 1", u"1", u"(2 + 3 × (4 − "}, {1, u"( 2 + 3 * ( 4 - 1 =", u"11", u"(2 + 3 × (4 − 1)) ="},
    {1, u"2 ^ 3 ^ 2 =", u"64", u"2 ^ 3 ^ 2 ="}, {1, u"2 7 root 3 =", u"3", u"27 yroot 3 ="}, {1, u"3 0 sin", u"0.5", u"sin(30)"}, {1, u"9 0 tan", u"Invalid input", u"tan(90)"}, {1, u"1 atan", u"45", u"tan⁻¹(1)"}, {1, u". 5 asin", u"30", u"sin⁻¹(0.5)"},
    {1, u"1 0 !", u"3,628,800", u"fact(10)"}, {1, u"1 0 0 log + 1 =", u"3", u"log(100) + 1 ="}, {1, u"1 e^x ln", u"1", u"ln(e^(1))"}, {1, u"1 . 5 exp 1 0 =", u"15,000,000,000", u"15000000000 ="}, {1, u"2 exp neg 3 + 1 =", u"1.002", u"0.002 + 1 ="}, {1, u"2 exp 1 2 rub", u"2e+1", u""}, {1, u"2 exp rub", u"2", u""},
    {1, u"1 7 mod 5 =", u"2", u"17 Mod 5 ="}, {1, u"pi * 2 =", u"6.283185307179586476925286766559", u"π × 2 ="}, {1, u"9 9 9 9 ten", u"1e+9999", u"10^(9999)"}, {1, u"1 0 0 0 0 ten", u"Overflow", u"10^(10000)"}, {1, u"( 5 ) 3", u"3", u""},
    {1, u"1 / 3 = * 3 - 1 =", u"0", u"0.33333333333333333333333333333333 × 3 − 1 ="}, {1, u"8 sqrt * 2 sqrt =", u"4", u"√(8) × √(2) ="}, {1, u"( 2 + 3 ) sqr", u"25", u"sqr(2 + 3)"}, {0, u"3 * 5 neg =", u"-15", u"3 × -5 ="}, {0, u"= 5", u"5", u""}, {0, u"5 = + 2 =", u"7", u"5 + 2 ="},
};
struct Paste { const char16_t *text, *shown; };
static const Paste pastes[] = {{u"1,234.5", u"1,234.5"}, {u" -12 ", u"-12"}, {u"2+3*4=", u"20"}, {u"１２＋３=", u"15"}, {u"1.5E3", u"1,500"}, {u"hello", nullptr}, {u"", nullptr}, {u"7 ÷ 2 =", u"3.5"}, {u"−5", u"-5"}, {u"1.2.3", u"1.23"}, {u"+4", u"4"}, {u"-(2+3)=", u"-5"}};
int main() {
    int bad = 0;
    for (const Case& k : cases) for (int again = 0; again < 2; ++again) {
        Calc* c = new Calc; c->scientific = k.scientific; const char16_t* s = k.keys;
        while (*s) {
            u32 n = 0; while (s[n] && s[n] != ' ') ++n;
            c->key(Text(s, n)); s += n; while (*s == ' ') ++s;
            if (again && !c->wrong) { Calc* d = new Calc; d->unpack(c->pack()); delete c; c = d; }
        }
        if (!(c->shown() == Text(k.shown)) || !(c->line() == Text(k.line))) { ++bad; printf("WRONG "); out(k.keys); printf(again ? " (packed)" : ""); printf(" shows "); out(c->shown()); printf(" | "); out(c->line()); printf("   and not "); out(k.shown); printf(" | "); out(k.line); puts(""); }
        delete c;
    }
    for (const Paste& p : pastes) { Calc c; bool ok = c.paste(p.text); if (ok != (p.shown != nullptr) || (ok && !(c.shown() == Text(p.shown)))) { ++bad; printf("WRONG paste "); out(p.text); printf(" shows "); out(c.shown()); puts(""); } }
    printf("%d cases, %d wrong\n", (int)(sizeof cases / sizeof *cases * 2 + sizeof pastes / sizeof *pastes), bad); return bad > 0;
}
