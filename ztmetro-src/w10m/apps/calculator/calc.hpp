// calc.hpp: what the keys do. The standard calculator takes one step after the other (2 + 3 * 4 = 20), the scientific one
// knows brackets and which sign binds stronger (14), as Windows' own does.
#pragma once
#include "num.hpp"

struct Calc {
    struct Step { Num value; char16_t op; Text words; };  // value op ...; '(' has no value. words: how the value was written
    struct Done { Text words, result; };
    enum class Turn { Degrees, Radians, Grads };

    bool scientific = false, exponents = false;
    Turn turn = Turn::Degrees;
    List<Step> steps;       // what waits for its second number
    Text typed;             // the number being typed; empty: value is a result
    Num value; Text words;  // the number shown, and how it came about if it was not typed: "sin(30)"
    bool fresh = true;      // the next digit begins a new number
    bool given = false;     // there is a number since the last sign, bracket or =
    bool wrong = false;     // an error is shown: only a new start goes on
    const char16_t* why = nullptr;
    char16_t last_op = 0; Num last;  // = again repeats the last step
    Text before;            // the line above the number once = was pressed
    Num memory; bool remembers = false;
    List<Done> history;     // the newest first

    int digits() const { return scientific ? 32 : 16; }
    Text print(const Num& n, int d, bool e = false) const { char b[80]; int k = ::print(n, b, d, e); char16_t w[80]; for (int i = 0; i < k; ++i) w[i] = (char16_t)b[i]; return Text(w, (u32)k); }
    static Text grouped(const Text& s) {  // 1234567.5 -> 1,234,567.5
        Letters l; u32 from = s[0] == '-', to = from; while (s[to] >= '0' && s[to] <= '9') ++to;
        for (u32 i = 0; i < s.size(); ++i) { if (i > from && i < to && !((to - i) % 3)) l.add(','); l.add(s[i]); }
        return text_of(l);
    }
    Text plain() const { return typed ? typed : print(value, digits(), exponents); }  // as it is copied
    Text shown() const { return wrong ? Text(why) : grouped(plain()); }
    static Text sign(char16_t op) { switch (op) { case '+': return u" + "; case '-': return u" − "; case '*': return u" × "; case '/': return u" ÷ "; case '^': return u" ^ "; case 'r': return u" yroot "; case 'm': return u" Mod "; } return Text(); }
    Text line() const {
        if (steps.size() == 0) return before ? before : words;
        Letters l; for (Step& s : steps) { if (s.op == '(') l << u'('; else l << s.words << sign(s.op); }
        l << words; return text_of(l);
    }
    int open() const { int n = 0; for (Step& s : steps) n += s.op == '('; return n; }

    void clear() { steps.clear(); typed = Text(); value = Num(); words = before = Text(); fresh = true; given = wrong = false; last_op = 0; }
    void fail(const char16_t* reason) { Text w = line(); clear(); before = w; wrong = true; why = reason; }
    static Num number(const Text& s) { char b[100]; u32 n = min(s.size(), 99); for (u32 i = 0; i < n; ++i) b[i] = (char)s[i]; b[n] = 0; return parse(b); }
    void settle() { if (typed) { value = number(typed); typed = Text(); } }  // what was typed is a number now
    Text written() { if (words) return words; return print(value, digits()); }
    void check() { if (value.bad) fail(tr(u"Invalid input", u"无效输入")); else if (value.ten() > 9999) fail(tr(u"Overflow", u"溢出")); else if (value.ten() < -9999) value = Num(); }

    static int strength(char16_t op) { switch (op) { case '+': case '-': return 1; case '*': case '/': case 'm': return 2; case '^': case 'r': return 3; } return 0; }
    void apply(char16_t op, const Num& a, const Num& b) {
        if (op == '/' && b.zero()) { fail(a.zero() ? tr(u"Result is undefined", u"结果未定义") : tr(u"Cannot divide by zero", u"除数不能为零")); return; }
        switch (op) {
        case '+': value = a + b; break; case '-': value = a - b; break; case '*': value = a * b; break; case '/': value = a / b; break;
        case '^': value = power(a, b); break; case 'r': value = nth_root(a, b); break; case 'm': value = modulo(a, b); break;
        }
        // What cancels but for the rounding is zero: 1/3 * 3 - 1.
        if ((op == '+' || op == '-') && !value.zero() && value.ten() < max(a.ten(), b.ten()) - 44) value = Num();
        check();
    }
    void reduce(int least) {  // carries out what waits and binds at least so strongly
        while (!wrong && steps.size() && steps.last().op != '(' && strength(steps.last().op) >= least) {
            Step s = steps.last(); Text right = written(); steps.cut(steps.size() - 1);
            words = s.words + sign(s.op) + right; apply(s.op, s.value, value);
        }
    }
    void digit(char16_t c) {
        if (wrong) clear();
        if (fresh && !typed) { if (!steps.size()) before = Text(); words = Text(); typed = c == '.' ? u"0" : u""; }
        fresh = false; given = true;
        int e = typed.find(u"e"); u32 count = 0; bool begun = false;
        for (u32 i = 0; i < (e < 0 ? typed.size() : (u32)e); ++i) if (typed[i] >= '0' && typed[i] <= '9') { if (typed[i] != '0' || typed.find(u".") >= 0) begun = true; count += begun; }
        if (e >= 0) { if (c != '.' && typed.size() - (u32)e < 6) { if (typed.mid((u32)e + 2) == u"0") typed = typed.mid(0, (u32)e + 2); typed += Text(&c, 1); } return; }
        if (c == '.') { if (typed.find(u".") < 0) typed += u"."; return; }
        if ((int)count >= digits()) return;
        if (typed == u"0") typed = Text(); else if (typed == u"-0") typed = u"-";
        typed += Text(&c, 1);
    }
    void binary(char16_t op) {
        if (wrong) return;
        if (!given && steps.size() && steps.last().op != '(') {  // another sign instead of the last one
            Step s = steps.last(); steps.cut(steps.size() - 1); value = s.value; words = s.words; before = Text(); steps_with(op); return;
        }
        settle(); before = Text(); steps_with(op);
    }
    void steps_with(char16_t op) {
        if (scientific) reduce(strength(op)); else reduce(0);
        if (wrong) return;
        Num v = value; steps.add({v, op, written()}); words = Text(); fresh = true; given = false; last_op = 0;
    }
    void equals() {
        if (wrong) { clear(); return; }
        settle(); Text w;
        if (!steps.size() && last_op) { w = written() + sign(last_op) + print(last, digits()); words = Text(); apply(last_op, value, last); }
        else {
            if (steps.size() && steps.last().op != '(') last_op = steps.last().op, last = value;
            Text shown_words = line_with(written());
            while (!wrong && steps.size()) { reduce(0); if (!wrong && steps.size() && steps.last().op == '(') { steps.cut(steps.size() - 1); words = u"(" + written() + u")"; } }
            w = shown_words;
        }
        if (wrong) { before = w + u" ="; return; }
        words = Text(); before = w + u" ="; fresh = true; given = false;
        history.insert(0, {w + u" =", grouped(print(value, digits(), exponents))}); if (history.size() > 50) history.cut(50);
    }
    Text line_with(const Text& end) const {
        Letters l; int n = 0; for (Step& s : steps) { if (s.op == '(') l << u'(', ++n; else l << s.words << sign(s.op); }
        l << end; while (n--) l << u')'; return text_of(l);
    }
    void percent() {
        if (wrong) return;
        settle(); before = Text();
        if (steps.size() && (steps.last().op == '+' || steps.last().op == '-')) value = steps.last().value * value / Num(100); else value = value / Num(100);
        words = print(value, digits()); fresh = given = true; check();
    }
    void negate() {
        if (wrong) return;
        if (typed) {
            int e = typed.find(u"e");
            if (e >= 0) typed = typed.mid(0, (u32)e + 1) + (typed[(u32)e + 1] == '-' ? u"+" : u"-") + typed.mid((u32)e + 2);
            else typed = typed[0] == '-' ? typed.mid(1) : u"-" + typed;
            return;
        }
        if (value.zero()) return;
        value = -value; if (words) words = u"negate(" + words + u")"; before = Text(); fresh = given = true;
    }
    template <typename F> void unary(const char16_t* front, F f, const char16_t* behind = u")") {
        if (wrong) return;
        settle(); words = Text(front) + (words.starts(u"(") && Text(front).ends(u"(") ? words.mid(1, words.size() - 2) : written()) + behind; before = Text(); value = f(value); fresh = given = true; check();
    }
    Num around() const { return turn == Turn::Degrees ? Num(360) : turn == Turn::Grads ? Num(400) : pi() * Num(2); }
    void angle(const char16_t* front, char what, bool back) {
        unary(front, [&](const Num& x) {
            if (back) return (what == 's' ? asin(x) : what == 'c' ? acos(x) : atan(x)) * around() / (pi() * Num(2));
            Num s, c; if (!sincos(x, around(), s, c)) return Num::error();
            return what == 's' ? s : what == 'c' ? c : c.zero() ? Num::error() : s / c;
        });
        if (back && !wrong) value = value.rounded(40);
    }
    void bracket(bool begin) {
        if (wrong) return;
        if (begin) { if (given) binary('*'); before = Text(); steps.add({Num(), '(', Text()}); value = Num(); words = Text(); fresh = true; given = false; return; }
        if (!open()) return;
        settle(); while (!wrong && steps.last().op != '(') reduce(0);
        if (wrong) return;
        steps.cut(steps.size() - 1); words = u"(" + written() + u")"; fresh = given = true;
    }
    void put(const Num& n, const Text& how = Text()) { if (wrong) clear(); if (!steps.size()) before = Text(); typed = Text(); value = n; words = how; fresh = given = true; }
    void rub() {
        if (wrong) { clear(); return; }
        if (!typed) { if (!steps.size()) before = Text(); return; }
        int e = typed.find(u"e"); u32 n = typed.size();
        if (e >= 0) typed = n - (u32)e <= 3 ? (typed[(u32)e + 2] != '0' ? typed.mid(0, (u32)e + 2) + u"0" : typed.mid(0, (u32)e)) : typed.mid(0, n - 1);
        else typed = typed.mid(0, n - 1);
        if (!typed || typed == u"-") typed = u"0";
    }
    void with_exponent() { if (wrong) return; if (!typed) { if (!value.zero() || fresh) typed = u"0", words = Text(), fresh = false, given = true; } if (typed.find(u"e") < 0) typed += u"e+0"; }

    // All of it as text, and back: Windows may end the app while it sleeps.
    Text pack() const {
        Letters l; auto n = [&](const Num& x) { l << print(x, 54, true) << u'\t'; };
        l << (scientific ? u'1' : u'0') << (exponents ? u'1' : u'0') << (char16_t)(u'0' + (int)turn) << (fresh ? u'1' : u'0') << (given ? u'1' : u'0') << (remembers ? u'1' : u'0') << (last_op ? last_op : u' ') << u'\t';
        n(value); n(last); n(memory); l << typed << u'\t' << words << u'\t' << before << u'\t';
        for (const Step& s : steps) { n(s.value); l << s.op << u'\t' << s.words << u'\t'; }
        return text_of(l);
    }
    void unpack(const Text& t) {
        List<Text> f; u32 from = 0; for (u32 i = 0; i < t.size(); ++i) if (t[i] == '\t') f.add(t.mid(from, i - from)), from = i + 1;
        if (f.size() < 7 || f[0].size() < 7) return;
        const Text& b = f[0]; scientific = b[0] == '1'; exponents = b[1] == '1'; turn = (Turn)(b[2] - '0'); fresh = b[3] == '1'; given = b[4] == '1'; remembers = b[5] == '1'; last_op = b[6] == ' ' ? 0 : b[6];
        value = number(f[1]); last = number(f[2]); memory = number(f[3]); typed = f[4]; words = f[5]; before = f[6];
        for (u32 i = 7; i + 2 < f.size(); i += 3) steps.add({number(f[i]), f[i + 1][0], f[i + 2]});
    }

    // One key, by the name that its button has in the page.
    void key(const Text& k) {
        char16_t c = k.size() == 1 ? k[0] : 0; Num one(1);
        if ((c >= '0' && c <= '9') || c == '.') digit(c);
        else if (c == '+' || c == '-' || c == '*' || c == '/' || c == '^') binary(c);
        else if (c == '=') equals();
        else if (c == '(' || c == ')') bracket(c == '(');
        else if (c == '%') percent();
        else if (c == '!') unary(u"fact(", factorial);
        else if (c == 'C') clear();
        else if (k == u"CE") { if (wrong) clear(); else { typed = u"0"; words = Text(); fresh = false; given = true; if (!steps.size()) before = Text(); } }
        else if (k == u"rub") rub();
        else if (k == u"neg") negate();
        else if (k == u"sqrt") unary(u"√(", root2);
        else if (k == u"sqr") unary(u"sqr(", [](const Num& x) { return x * x; });
        else if (k == u"cube") unary(u"cube(", [](const Num& x) { return x * x * x; });
        else if (k == u"inv") { settle(); if (value.zero()) { words = u"1/(" + written() + u")"; fail(tr(u"Cannot divide by zero", u"除数不能为零")); } else unary(u"1/(", [&](const Num& x) { return one / x; }); }
        else if (k == u"root") binary('r');
        else if (k == u"mod") binary('m');
        else if (k == u"exp") with_exponent();
        else if (k == u"ten") unary(u"10^(", [](const Num& x) { return power(Num(10), x); });
        else if (k == u"e^x") unary(u"e^(", exp);
        else if (k == u"log") unary(u"log(", log10);
        else if (k == u"ln") unary(u"ln(", ln);
        else if (k == u"sin") angle(u"sin(", 's', false);
        else if (k == u"cos") angle(u"cos(", 'c', false);
        else if (k == u"tan") angle(u"tan(", 't', false);
        else if (k == u"asin") angle(u"sin⁻¹(", 's', true);
        else if (k == u"acos") angle(u"cos⁻¹(", 'c', true);
        else if (k == u"atan") angle(u"tan⁻¹(", 't', true);
        else if (k == u"pi") put(pi(), u"π");
        else if (k == u"e") put(exp(one), u"e");
        else if (k == u"MC") memory = Num(), remembers = false;
        else if (k == u"MR") { if (remembers) put(memory); }
        else if (wrong) return;
        else if (k == u"MS" || k == u"M+" || k == u"M-") { settle(); memory = k[1] == 'S' ? value : k[1] == '+' ? memory + value : memory - value; remembers = true; fresh = true; }
    }
    // What somebody copied: a number with or without its commas, or a calculation, which is typed in key by key.
    bool paste(const Text& t) {
        Letters l; bool number_only = true;
        for (u32 i = 0; i < t.size(); ++i) {
            char16_t c = t[i];
            if (c >= 0xFF01 && c <= 0xFF5E) c = (char16_t)(c - 0xFEE0);  // the wide forms of a Chinese keyboard
            if (c == ' ' || c == ',' || c == '\r' || c == '\n' || c == '\t' || c == 0xA0 || c == 0x202F) continue;
            if (c == 0x2212 || c == 0x2013) c = '-'; else if (c == 0xD7) c = '*'; else if (c == 0xF7) c = '/'; else if (c == 'E') c = 'e';
            if (!((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' || c == '*' || c == '/' || c == '(' || c == ')' || c == '^' || c == '%' || c == '=' || c == 'e') || l.size() > 200) return false;
            l.add(c);
        }
        if (!l.size()) return false;
        u32 i = 0, figures = 0, points = 0; if (l[0] == '-' || l[0] == '+') ++i;
        for (; i < l.size() && ((l[i] >= '0' && l[i] <= '9') || l[i] == '.'); ++i) l[i] == '.' ? ++points : ++figures;
        if (i < l.size() && l[i] == 'e' && figures) { ++i; if (i < l.size() && (l[i] == '-' || l[i] == '+')) ++i; u32 from = i; while (i < l.size() && l[i] >= '0' && l[i] <= '9') ++i; if (i == from) figures = 0; }
        number_only = i == l.size() && figures && points < 2;
        if (number_only) { Text s = text_of(l); put(number(s[0] == '+' ? s.mid(1) : s)); check(); return true; }
        if (points > 1 && figures == 0) return false;
        if ((l[0] == '-' || l[0] == '+') && fresh && !typed) { key(u"0"); }  // -(2 + 3) and the like
        for (char16_t c : l) { if (c == 'e') return true; key(Text(&c, 1)); if (wrong) break; }
        return true;
    }
};
