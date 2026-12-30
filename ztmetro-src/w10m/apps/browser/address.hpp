// address.hpp: what becomes of the words in the address field, and what is shown of an address. No Windows calls: test/.
#pragma once
#include "files.hpp"
inline bool blank_sign(char16_t c) { return c <= ' ' || c == 0x3000 || c == 0xA0; }
inline Text trimmed(const Text& t) { u32 a = 0, b = t.size(); while (a < b && blank_sign(t[a])) ++a; while (b > a && blank_sign(t[b - 1])) --b; return t.mid(a, b - a); }
inline bool web_address(const Text& a) { Text l = a.mid(0, 8).lower(); return l.starts(u"http://") || l.starts(u"https://"); }
// Between "//" and the next "/", without a name and password before "@" and without the port.
inline Text host_of(const Text& a) {
    int from = a.find(u"://"); if (from < 0) return Text();
    u32 b = (u32)from + 3, e = b; while (e < a.size() && a[e] != '/' && a[e] != '?' && a[e] != '#' && a[e] != '\\') ++e;
    for (u32 i = b; i < e; ++i) if (a[i] == '@') b = i + 1;
    u32 end = b; if (b < e && a[b] == '[') { while (end < e && a[end] != ']') ++end; if (end < e) ++end; } else while (end < e && a[end] != ':') ++end;
    return a.mid(b, end - b).lower();
}
// Without a name and password: they are never written down.
inline Text without_login(const Text& a) {
    int from = a.find(u"://"); if (from < 0) return a;
    u32 b = (u32)from + 3, at = b; for (u32 i = b; i < a.size() && a[i] != '/' && a[i] != '?' && a[i] != '#' && a[i] != '\\'; ++i) if (a[i] == '@') at = i + 1;
    return at == b ? a : a.mid(0, b) + a.mid(at);
}
inline Text escaped(const Text& t) {
    Letters l; auto b = utf8(t); for (u32 i = 0; i < b.n; ++i) { u8 c = b.p[i]; if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.' || c == '~') l.add(c); else l << u'%' << (char16_t)u"0123456789ABCDEF"[c >> 4] << (char16_t)u"0123456789ABCDEF"[c & 15]; }
    return text_of(l);
}
inline bool numbers_only(const Text& host) { int dots = 0; for (u32 i = 0; i < host.size(); ++i) if (host[i] == '.') ++dots; else if (host[i] < '0' || host[i] > '9') return false; return dots == 3; }
// Whether words are an address without http: a name with a dot in it (and letters or digits around that), localhost, or
// something with a port.
inline bool looks_like_address(const Text& t) {
    u32 e = 0; while (e < t.size() && t[e] != '/' && t[e] != '?' && t[e] != '#') { if (blank_sign(t[e]) || t[e] == '@' || t[e] == '"') return false; ++e; }
    for (u32 i = e; i < t.size(); ++i) if (blank_sign(t[i])) return false;
    Text host = t.mid(0, e).lower(); int colon = host.rfind(':'); bool port = false;
    if (colon > 0) { port = (u32)colon + 1 < host.size(); for (u32 i = (u32)colon + 1; i < host.size(); ++i) port &= host[i] >= '0' && host[i] <= '9'; if (!port) return false; host = host.mid(0, (u32)colon); }
    if (host == u"localhost" || port) return host.size() > 0;
    int dot = host.rfind('.'); if (dot <= 0 || (u32)dot + 2 >= host.size() + (numbers_only(host) ? 1 : 0)) return false;
    if (numbers_only(host)) return true;
    for (u32 i = (u32)dot + 1; i < host.size(); ++i) if (host[i] >= '0' && host[i] <= '9') return false;  // 3.14, file.v2
    return true;
}
// The address to open for what was typed; search is the address of a search with the words at its end. A name without a
// scheme gets https: what cannot do that says so, and the user decides. This machine and bare numbers get http.
inline Text address_for(const Text& typed, const Text& search) {
    Text t = trimmed(typed); if (!t) return t;
    if (web_address(t)) { bool inner = false; for (u32 i = 0; i < t.size(); ++i) inner |= blank_sign(t[i]); return inner ? search + escaped(t) : t; }
    if (!looks_like_address(t)) return search + escaped(t);
    Text host = host_of(u"http://" + t); return ((host == u"localhost" || numbers_only(host)) ? Text(u"http://") : Text(u"https://")) + t;
}
