// text.hpp: the bytes of a text file and the text in the editor, both ways, without a loss that nobody is told of. In the
// editor each line ends with \r, as XAML's TextBox has it; what the file had is kept beside it.
#pragma once
enum class Coding { Utf8, Utf16, Utf16Big, Page };
enum class Ends { CrLf, Lf, Cr };
struct Form {
    Coding coding = Coding::Utf8; bool mark = false; u32 page = 0; Ends ends = Ends::CrLf;  // mark: the file begins with U+FEFF
    bool operator==(const Form&) const = default;
    Text name() const { return coding == Coding::Utf8 ? Text(u"UTF-8") : coding == Coding::Utf16 ? Text(u"UTF-16") : coding == Coding::Utf16Big ? Text(u"UTF-16 BE") : page == 936 ? Text(u"GBK") : Text(u"Windows-") + Text::of(page); }
};
struct Reading { Text text; Form form; bool whole = true, is_text = true; };  // whole: saving the text gives the same characters again

// Of KernelBase.dll; the test has its own.
IMPORT int MultiByteToWideChar(u32, u32, const char*, int, char16_t*, int);
IMPORT int WideCharToMultiByte(u32, u32, const char16_t*, int, char*, int, const char*, int*);
constexpr u32 kErrInvalid = 8, kNoBestFit = 0x400;

inline bool from_page(u32 page, const u8* s, u32 n, Letters& l) {
    int m = MultiByteToWideChar(page, kErrInvalid, (const char*)s, (int)n, nullptr, 0); if (m <= 0) return false;
    l.clear(); l.reserve((u32)m); l.n = (u32)MultiByteToWideChar(page, kErrInvalid, (const char*)s, (int)n, l.p, m); return l.n == (u32)m;
}
// Which of the old code pages a text without a mark that is no UTF-8 has: in Chinese every sign has two bytes, and the
// letters of the others stand alone between plain ones.
inline bool looks_chinese(const u8* s, u32 n) {
    u32 even = 0, odd = 0;
    for (u32 i = 0; i < n;) { if (s[i] < 0x80) { ++i; continue; } u32 k = i; while (k < n && s[k] >= 0x80) ++k; ((k - i) & 1 ? odd : even) += 1; i = k; }
    return even > odd * 4;
}
// False if the coding has no sign for some letter.
inline bool writing(const Text& text, const Form& f, List<u8>& out) {
    out.clear(); Letters l; u32 n = text.size(); const char16_t* s = text.data(); l.reserve(n + n / 16);
    for (u32 i = 0; i < n; ++i) if (s[i] != '\r') l.add(s[i]); else { if (f.ends != Ends::Lf) l.add('\r'); if (f.ends != Ends::Cr) l.add('\n'); }
    if (f.coding == Coding::Page) {
        if (!l.n) return true;
        int bad = 0, m = WideCharToMultiByte(f.page, kNoBestFit, l.p, (int)l.n, nullptr, 0, nullptr, &bad); if (m <= 0) return false;
        out.reserve((u32)m); out.n = (u32)WideCharToMultiByte(f.page, kNoBestFit, l.p, (int)l.n, (char*)out.p, m, nullptr, &bad); return !bad && out.n == (u32)m;
    }
    if (f.coding == Coding::Utf8) {
        for (u32 i = 0; i < l.n; ++i) if (l[i] >= 0xD800 && l[i] < 0xE000) { if (l[i] < 0xDC00 && i + 1 < l.n && l[i + 1] >= 0xDC00 && l[i + 1] < 0xE000) ++i; else return false; }
        if (f.mark) out.add(0xEF), out.add(0xBB), out.add(0xBF);
        List<u8> b = utf8(text_of(l)); out.add(b.p, b.n); return true;
    }
    bool big = f.coding == Coding::Utf16Big; out.reserve(2 * l.n + 2);
    auto put = [&](char16_t c) { out.add((u8)(big ? c >> 8 : c)); out.add((u8)(big ? c : c >> 8)); };
    if (f.mark) put(0xFEFF);
    for (char16_t c : l) put(c);
    return true;
}
inline Reading reading(const u8* s, u32 n, bool chinese) {
    Reading r; Letters l;
    bool little = n >= 2 && s[0] == 0xFF && s[1] == 0xFE, big = n >= 2 && s[0] == 0xFE && s[1] == 0xFF;
    r.form.mark = little || big || (n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF);
    if (!r.form.mark && n >= 2 && !(n & 1)) {  // UTF-16 without a mark: zeros in every other place, and only there
        u32 zero[2] = {}; for (u32 i = 0; i < n; ++i) if (!s[i]) ++zero[i & 1];
        if (zero[1] > n / 4 && !zero[0]) little = true; else if (zero[0] > n / 4 && !zero[1]) big = true;
    }
    if (little || big) {
        r.form.coding = little ? Coding::Utf16 : Coding::Utf16Big; r.whole = !(n & 1); l.reserve(n / 2);
        for (u32 i = r.form.mark ? 2 : 0; i + 1 < n; i += 2) l.add((char16_t)(little ? s[i] | s[i + 1] << 8 : s[i] << 8 | s[i + 1]));
    } else {
        u32 skip = r.form.mark ? 3 : 0, wrong = 0; Text t = from_utf8(s + skip, n - skip, &wrong);
        if (wrong && !r.form.mark) {
            u32 page = chinese || looks_chinese(s, n) ? 936 : 1252;
            if (from_page(page, s, n, l) || (page != 1252 && from_page(page = 1252, s, n, l))) r.form.coding = Coding::Page, r.form.page = page, wrong = 0;
        }
        if (r.form.coding == Coding::Utf8) l << t;
        r.whole = !wrong;
    }
    // Every end of a line becomes \r; the usual one of the file is remembered.
    u32 both = 0, line = 0, back = 0, w = 0;
    for (u32 i = 0; i < l.n; ++i) {
        char16_t c = l[i]; if (!c) { r.is_text = r.whole = false; c = 0xFFFD; }
        if (c == '\r') { if (i + 1 < l.n && l[i + 1] == '\n') ++both, ++i; else ++back; } else if (c == '\n') ++line, c = '\r';
        l[w++] = c;
    }
    l.cut(w); if (line > both && line >= back) r.form.ends = Ends::Lf; else if (back > both) r.form.ends = Ends::Cr;
    r.text = text_of(l); List<u8> again;  // the proof
    if (r.whole && (both > 0) + (line > 0) + (back > 0) < 2) r.whole = writing(r.text, r.form, again) && again.n == n && !memcmp(again.p, s, n);
    return r;
}
// Where what is, from a place on and then from the start; small and capital letters of ASCII are the same. -1: nowhere.
inline int place_of(const Text& all, const Text& what, int from, bool backwards) {
    Text a = all.lower(), w = what.lower(); int n = (int)a.size(), m = (int)w.size(); const char16_t *s = a.data(), *t = w.data(); if (!m || m > n) return -1;
    int last = n - m; if (from < 0) from = last; if (from > last) from = backwards ? last : 0;
    for (int k = 0, i = from; k <= last; ++k) { if (s[i] == t[0] && !memcmp(s + i, t, 2 * (size_t)m)) return i; i = backwards ? (i ? i - 1 : last) : (i < last ? i + 1 : 0); }
    return -1;
}
