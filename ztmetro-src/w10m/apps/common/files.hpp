// files.hpp: UTF-8, and whole files read and written by their path.
#pragma once
#include "winrt.hpp"
IMPORT HANDLE CreateFile2(const char16_t*, u32, u32, u32, void*);
IMPORT int ReadFile(HANDLE, void*, u32, u32*, void*);
IMPORT int WriteFile(HANDLE, const void*, u32, u32*, void*);
IMPORT int FlushFileBuffers(HANDLE);
IMPORT int GetFileSizeEx(HANDLE, i64*);
IMPORT int CloseHandle(HANDLE);
IMPORT int MoveFileExW(const char16_t*, const char16_t*, u32);
IMPORT int DeleteFileW(const char16_t*);
IMPORT u32 GetLastError();
struct SystemTime { u16 year, month, weekday, day, hour, minute, second, milliseconds; };
IMPORT void GetLocalTime(SystemTime*);

// ---- UTF-8 ----
inline List<u8> utf8(const Text& t) {
    List<u8> o; u32 n = t.size(); const char16_t* s = t.data(); o.reserve(n + n / 8 + 4);
    for (u32 i = 0; i < n; ++i) {
        u32 c = s[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (s[++i] - 0xDC00);
        else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
        if (c < 0x80) o.add((u8)c);
        else if (c < 0x800) o.add((u8)(0xC0 | c >> 6)), o.add((u8)(0x80 | (c & 63)));
        else if (c < 0x10000) o.add((u8)(0xE0 | c >> 12)), o.add((u8)(0x80 | (c >> 6 & 63))), o.add((u8)(0x80 | (c & 63)));
        else o.add((u8)(0xF0 | c >> 18)), o.add((u8)(0x80 | (c >> 12 & 63))), o.add((u8)(0x80 | (c >> 6 & 63))), o.add((u8)(0x80 | (c & 63)));
    }
    return o;
}
// wrong counts the bytes that are no UTF-8 (each becomes U+FFFD).
inline Text from_utf8(const u8* s, u32 n, u32* wrong = nullptr) {
    Letters l; l.reserve(n); u32 bad = 0;
    for (u32 i = 0; i < n;) {
        u32 c = s[i], more = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : 9;
        bool ok = more < 9 && i + more < n; u32 v = more ? c & (0x3F >> more) : c;
        for (u32 k = 1; ok && k <= more; ++k) { ok = (s[i + k] & 0xC0) == 0x80; v = v << 6 | (s[i + k] & 63); }
        if (ok && ((more == 2 && (v < 0x800 || (v >= 0xD800 && v < 0xE000))) || (more == 3 && (v < 0x10000 || v > 0x10FFFF)))) ok = false;
        if (!ok) { l.add(0xFFFD); ++bad; ++i; continue; }
        if (v < 0x10000) l.add((char16_t)v); else l.add((char16_t)(0xD800 + ((v - 0x10000) >> 10))), l.add((char16_t)(0xDC00 + ((v - 0x10000) & 0x3FF)));
        i += more + 1;
    }
    if (wrong) *wrong = bad;
    return text_of(l);
}

// ---- files ----
inline bool read_file(const Text& path, List<u8>& out) {
    out.clear(); HANDLE f = CreateFile2(path.data(), 0x80000000, 1, 3, nullptr); if (f == (HANDLE)-1) return false;
    i64 size = 0; u32 got = 0; bool ok = GetFileSizeEx(f, &size) && size < 0x40000000;
    if (ok) { out.reserve((u32)size + 1); ok = !size || ReadFile(f, out.p, (u32)size, &got, nullptr); out.n = got; ok = ok && got == size; }
    CloseHandle(f); return ok;
}
// Either the old contents or the new ones are there, whenever the app ends: written beside it, then put in its place.
inline bool write_file(const Text& path, const void* data, u32 n) {
    Text beside = path + u".new"; HANDLE f = CreateFile2(beside.data(), 0x40000000, 0, 2, nullptr); if (f == (HANDLE)-1) { failed((HRESULT)GetLastError(), __builtin_return_address(0)); return false; }
    u32 done = 0; bool ok = (!n || WriteFile(f, data, n, &done, nullptr)) && done == n && FlushFileBuffers(f); CloseHandle(f);
    ok = ok && MoveFileExW(beside.data(), path.data(), 1 | 8 /*replace, write through*/); if (!ok) failed((HRESULT)GetLastError(), __builtin_return_address(0));
    return ok;
}
// Adds a line; a file of 64 KB begins anew.
inline void append_line(const Text& path, const Text& line) {
    HANDLE f = CreateFile2(path.data(), 4 /*append*/, 3, 4, nullptr); if (f == (HANDLE)-1) return;
    i64 size = 0; GetFileSizeEx(f, &size); if (size > 65536) { CloseHandle(f); DeleteFileW(path.data()); f = CreateFile2(path.data(), 4, 3, 4, nullptr); if (f == (HANDLE)-1) return; }
    SystemTime t; GetLocalTime(&t); auto two = [](int v) { return Text::of(v, 2); };
    auto b = utf8(two(t.month) + u"-" + two(t.day) + u" " + two(t.hour) + u":" + two(t.minute) + u":" + two(t.second) + u" " + line + u"\r\n"); u32 n; WriteFile(f, b.p, b.n, &n, nullptr); CloseHandle(f);
}
