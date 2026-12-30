// base_host.hpp: base.hpp on the computer that builds, for tests of code without a window: Windows' strings by the C library.
#pragma once
#define base_host 1
#include <cstdlib>
#include <cstring>
#include <new>
#include "base.hpp"
struct HSTRING__ { u32 refs, n; char16_t s[1]; };
extern "C" {
inline HANDLE GetProcessHeap() { return nullptr; }
inline void* HeapAlloc(HANDLE, u32, size_t n) { return calloc(1, n); }
inline int HeapFree(HANDLE, u32, void* p) { free(p); return 1; }
inline void OutputDebugStringW(const char16_t*) {}
inline HRESULT WindowsCreateString(const char16_t* s, u32 n, HSTRING* out) { *out = nullptr; if (n) { HSTRING h = (HSTRING)calloc(1, sizeof(HSTRING__) + 2 * n); h->refs = 1; h->n = n; memcpy(h->s, s, 2 * n); *out = h; } return 0; }
inline HRESULT WindowsDuplicateString(HSTRING h, HSTRING* out) { if (h) ++h->refs; *out = h; return 0; }
inline HRESULT WindowsDeleteString(HSTRING h) { if (h && !--h->refs) free(h); return 0; }
inline const char16_t* WindowsGetStringRawBuffer(HSTRING h, u32* n) { if (n) *n = h ? h->n : 0; return h ? h->s : u""; }
inline HRESULT WindowsConcatString(HSTRING a, HSTRING b, HSTRING* out) {
    u32 n = a ? a->n : 0, m = b ? b->n : 0; HSTRING h = nullptr;
    if (n + m) { h = (HSTRING)calloc(1, sizeof(HSTRING__) + 2 * (n + m)); h->refs = 1; h->n = n + m; if (n) memcpy(h->s, a->s, 2 * n); if (m) memcpy(h->s + n, b->s, 2 * m); }
    *out = h; return 0;
}
}
