// text_test.cpp: files of all kinds go through the editor's form and back
#define IMPORT extern "C"
#include <cstdio>
#include "base_host.hpp"
#include <iconv.h>
#include <string>
#include <vector>
// Only what text.hpp uses of files.hpp and of Windows.
typedef std::string S;
static bool convert(const char* to, const char* from, const char* s, size_t n, S& out) {
    iconv_t c = iconv_open(to, from); std::vector<char> b(n * 4 + 16); char *in = (char*)s, *o = b.data(); size_t left = n, room = b.size();
    bool ok = iconv(c, &in, &left, &o, &room) == 0 && !left; iconv_close(c); out.assign(b.data(), b.size() - room); return ok;
}
static const char* page_name(u32 p) { return p == 936 ? "CP936" : "CP1252"; }
IMPORT int MultiByteToWideChar(u32 page, u32, const char* s, int n, char16_t* out, int) { S o; if (!convert("UTF-16LE", page_name(page), s, (size_t)n, o)) return 0; if (out) memcpy(out, o.data(), o.size()); return (int)o.size() / 2; }
IMPORT int WideCharToMultiByte(u32 page, u32, const char16_t* s, int n, char* out, int, const char*, int* bad) { S o; if (!convert(page_name(page), "UTF-16LE", (const char*)s, (size_t)n * 2, o)) { *bad = 1; return 1; } if (out) memcpy(out, o.data(), o.size()); return (int)o.size(); }
#include "utf.inc"
#include "../text.hpp"

static int bad = 0, cases = 0;
static void check(bool ok, const char* what) { ++cases; if (!ok) ++bad, printf("WRONG: %s\n", what); }
static S to(const char* page, const char* utf8_text) { S o; convert(page, "UTF-8", utf8_text, strlen(utf8_text), o); return o; }
static Reading rd(const S& b, bool zh = false) { return reading((const u8*)b.data(), (u32)b.size(), zh); }
static S wr(const Text& t, const Form& f, bool* ok = nullptr) { List<u8> o; bool w = writing(t, f, o); if (ok) *ok = w; return S((char*)o.p, o.n); }
static void same(const S& b, const char* what, const char* form, bool zh = false) {
    Reading r = rd(b, zh); check(r.whole, what); Text n = r.form.name(); S name; for (u32 i = 0; i < n.size(); ++i) name += (char)n[i];
    check(name == form, (S(what) + " is taken for " + name).c_str()); bool ok; S back = wr(r.text, r.form, &ok); check(ok && back == b, (S(what) + ": written back differently").c_str());
}
int main() {
    const char* zh = "你好，世界。\r\n第二行 line two\r\n"; const char* fr = "Café à la crème, déjà vu\r\nÇa va\r\n"; S big("\xFE\xFF", 2), little("\xFF\xFE", 2), mark("\xEF\xBB\xBF");
    same("", "empty", "UTF-8"); same("plain\r\ntext", "plain", "UTF-8"); same(zh, "Chinese", "UTF-8"); same(mark + zh, "Chinese with a mark", "UTF-8"); same("a\nb\nc\n", "ends of Unix", "UTF-8"); same("a\rb\rc", "ends of the old Mac", "UTF-8");
    same("😀 and 𠮷\n", "signs of two units", "UTF-8"); same(little + to("UTF-16LE", zh), "UTF-16", "UTF-16"); same(big + to("UTF-16BE", zh), "UTF-16 BE", "UTF-16 BE"); same(to("UTF-16LE", "hello world\r\n"), "UTF-16 without a mark", "UTF-16");
    same(to("UTF-16BE", "hello world\r\n"), "UTF-16 BE without a mark", "UTF-16 BE"); same(little, "only a mark", "UTF-16"); same(mark, "only a mark of UTF-8", "UTF-8");
    same(to("CP936", zh), "GBK for a Chinese user", "GBK", true); same(to("CP936", zh), "GBK for an English user", "GBK"); same(to("CP1252", fr), "Windows-1252", "Windows-1252"); same(to("CP936", "名=值\n[节]\nkey=中文\n"), "a GBK ini file", "GBK");
    Reading r = rd("a\r\nb\nc\r\nd"); check(r.form.ends == Ends::CrLf && r.text == Text(u"a\rb\rc\rd") && r.whole, "mixed ends"); check(wr(r.text, r.form) == "a\r\nb\r\nc\r\nd", "mixed ends become the usual one");
    r = rd("a\nb\nc\r\nd"); check(r.form.ends == Ends::Lf, "mixed ends, more of Unix");
    r = rd(S("ab\0c\xff\x80", 6)); check(!r.is_text, "a program is no text"); r = rd(mark + "a\xff" "b"); check(!r.whole && r.is_text, "damaged UTF-8 with a mark"); r = rd(little + "abc"); check(!r.whole, "half a unit at the end");
    Form f; f.coding = Coding::Page; f.page = 936; bool ok; wr(u"中文 😀", f, &ok); check(!ok, "GBK has no smile"); f.page = 1252; wr(u"中文", f, &ok); check(!ok, "1252 has no Chinese"); wr(u"é\r", f, &ok); check(ok, "1252 has an e");
    f = Form(); char16_t half[] = {'a', 0xD83D, 'b', 0}; wr(half, f, &ok); check(!ok, "half a pair is no UTF-8"); f.coding = Coding::Utf16; S h = wr(half, f, &ok); check(ok && h.size() == 6, "but UTF-16 keeps it");
    // Every sign of two bytes in GBK, and every sign of Unicode outside the pairs.
    int n = 0; for (int a = 0x81; a < 0xFF; ++a) for (int b = 0x40; b < 0xFF; ++b) { S s = {(char)a, (char)b, '\n'}; List<u8> o; Letters l; if (!from_page(936, (const u8*)s.data(), 3, l)) continue; Form g; g.coding = Coding::Page; g.page = 936; g.ends = Ends::Lf; Reading q = rd(s, true); if (q.whole && q.form.coding == Coding::Page) { ++n; if (wr(q.text, q.form) != s) ++bad, printf("WRONG: GBK %02x%02x\n", a, b); } }
    Letters all; for (u32 c = 1; c < 0x10000; ++c) if (!(c >= 0xD800 && c < 0xE000) && c != '\n') all.add((char16_t)c); Text t = text_of(all);
    for (Coding c : {Coding::Utf8, Coding::Utf16, Coding::Utf16Big}) for (Ends e : {Ends::CrLf, Ends::Lf, Ends::Cr}) { Form g; g.coding = c; g.mark = true; g.ends = e; Reading q = rd(wr(t, g)); check(q.whole && q.text == t && q.form.ends == e, "all signs"); }
    Text p = u"One two one TWO"; check(place_of(p, u"one", 0, false) == 0 && place_of(p, u"one", 1, false) == 8 && place_of(p, u"one", 9, false) == 0 && place_of(p, u"two", 11, true) == 4 && place_of(p, u"two", -1, true) == 12 && place_of(p, u"three", 0, false) == -1 && place_of(p, u"", 0, false) == -1, "find");
    printf("%d cases and %d signs of GBK, %d wrong\n", cases, n, bad); return bad > 0;
}
