// Each app is one source file, so what stands here is there once.
// base.hpp: what C++ has in its library and we have not: there is no C runtime and no SDK here. Types, memory, List, Ref,
// Text, and the parts of <coroutine> and <initializer_list> that the compiler asks for.
#pragma once
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef signed char i8;
typedef short i16;
typedef int i32;
typedef long long i64;
#ifndef base_host
typedef __SIZE_TYPE__ size_t;
#endif
typedef i32 HRESULT;
typedef void* HANDLE;
typedef struct HSTRING__* HSTRING;
struct GUID {
    u32 a; u16 b, c; u8 d[8];
    constexpr bool operator==(const GUID&) const = default;
};
#ifndef IMPORT
#define IMPORT extern "C" __declspec(dllimport)
#endif

IMPORT HANDLE GetProcessHeap();
IMPORT void* HeapAlloc(HANDLE, u32, size_t);
IMPORT int HeapFree(HANDLE, u32, void*);
IMPORT void OutputDebugStringW(const char16_t*);
IMPORT void* GetModuleHandleW(const char16_t*);
IMPORT HRESULT WindowsCreateString(const char16_t*, u32, HSTRING*);
IMPORT HRESULT WindowsDuplicateString(HSTRING, HSTRING*);
IMPORT HRESULT WindowsDeleteString(HSTRING);
IMPORT HRESULT WindowsConcatString(HSTRING, HSTRING, HSTRING*);
IMPORT const char16_t* WindowsGetStringRawBuffer(HSTRING, u32*);

#ifndef base_host
extern "C" inline __attribute__((used)) void* memset(void* d, int c, size_t n) { for (u8* p = (u8*)d; n--;) *p++ = (u8)c; return d; }
extern "C" inline __attribute__((used)) void* memcpy(void* d, const void* s, size_t n) { u8* p = (u8*)d; for (const u8* q = (const u8*)s; n--;) *p++ = *q++; return d; }
extern "C" inline __attribute__((used)) void* memmove(void* d, const void* s, size_t n) {
    u8* p = (u8*)d; const u8* q = (const u8*)s;
    if (p < q) while (n--) *p++ = *q++; else while (n--) p[n] = q[n];
    return d;
}
extern "C" inline __attribute__((used)) int memcmp(const void* a, const void* b, size_t n) {
    for (const u8 *p = (const u8*)a, *q = (const u8*)b; n--; ++p, ++q) if (*p != *q) return *p - *q;
    return 0;
}
extern "C" __attribute__((selectany)) int _fltused = 0;
void* operator new(size_t n) { return HeapAlloc(GetProcessHeap(), 8, n); }
inline void* operator new(size_t, void* at) noexcept { return at; }
void operator delete(void* p) noexcept { if (p) HeapFree(GetProcessHeap(), 0, p); }
void operator delete(void* p, size_t) noexcept { if (p) HeapFree(GetProcessHeap(), 0, p); }
#endif

template <typename T> struct Bare { using type = T; };
template <typename T> struct Bare<T&> { using type = T; };
template <typename T> struct Bare<T&&> { using type = T; };
template <typename T> struct Pointee { using type = T; };
template <typename T> struct Pointee<T*> { using type = T; };
template <typename T> struct Same { using type = T; };
template <typename T> constexpr typename Bare<T>::type&& move(T&& t) { return static_cast<typename Bare<T>::type&&>(t); }
template <typename T> constexpr T min(T a, typename Same<T>::type b) { return a < b ? a : b; }
template <typename T> constexpr T max(T a, typename Same<T>::type b) { return a < b ? b : a; }

struct IUnknown {
    static constexpr GUID iid{0, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
    virtual HRESULT QueryInterface(const GUID&, void**) = 0;
    virtual u32 AddRef() = 0;
    virtual u32 Release() = 0;
};
struct IInspectable : IUnknown {
    static constexpr GUID iid{0xaf86e2e0, 0xb12d, 0x4c6a, {0x9c, 0x5a, 0xd7, 0xaa, 0x65, 0x10, 0x1e, 0x90}};
    virtual HRESULT GetIids(u32*, GUID**) = 0;
    virtual HRESULT GetRuntimeClassName(HSTRING*) = 0;
    virtual HRESULT GetTrustLevel(u32*) = 0;
};

// A reference that counts. It becomes the plain pointer wherever one is asked for.
template <typename T> struct Ref {
    T* p = nullptr;
    Ref() = default;
    Ref(decltype(nullptr)) {}
    Ref(T* q) : p(q) { if (p) ((IUnknown*)p)->AddRef(); }
    Ref(const Ref& o) : Ref(o.p) {}
    Ref(Ref&& o) : p(o.p) { o.p = nullptr; }
    ~Ref() { if (p) ((IUnknown*)p)->Release(); }
    Ref& operator=(Ref o) { T* q = p; p = o.p; o.p = q; return *this; }
    static Ref take(T* q) { Ref r; r.p = q; return r; }  // of a reference that is ours already
    T** out() { *this = nullptr; return __builtin_addressof(p); }  // for a function that returns one
    T* operator->() const { return p; }
    operator T*() const { return p; }
};

// A string of Windows: cheap to copy, never changed. Text::builder makes long ones.
struct Text {
    HSTRING h = nullptr;
    Text() = default;
    Text(const char16_t* s) { u32 n = 0; while (s[n]) ++n; WindowsCreateString(s, n, &h); }
    Text(const char16_t* s, u32 n) { WindowsCreateString(s, n, &h); }
    Text(const Text& o) { WindowsDuplicateString(o.h, &h); }
    Text(Text&& o) : h(o.h) { o.h = nullptr; }
    ~Text() { WindowsDeleteString(h); }
    Text& operator=(Text o) { HSTRING q = h; h = o.h; o.h = q; return *this; }
    static Text take(HSTRING s) { Text t; t.h = s; return t; }
    static Text of(i64 v, int digits = 1) {
        char16_t b[24]; int n = 24; bool minus = v < 0; u64 u = minus ? 0 - (u64)v : (u64)v;
        do b[--n] = (char16_t)(u'0' + u % 10), --digits; while ((u /= 10) || digits > 0);
        if (minus) b[--n] = '-';
        return Text(b + n, 24 - n);
    }
    HSTRING* out() { *this = Text(); return &h; }
    operator HSTRING() const { return h; }
    u32 size() const { u32 n; WindowsGetStringRawBuffer(h, &n); return n; }
    const char16_t* data() const { return WindowsGetStringRawBuffer(h, nullptr); }  // ends with 0
    char16_t operator[](u32 i) const { return data()[i]; }
    explicit operator bool() const { return h; }
    bool operator==(const Text& o) const { u32 n = size(); return n == o.size() && !memcmp(data(), o.data(), 2 * n); }
    Text operator+(const Text& o) const { Text t; WindowsConcatString(h, o.h, &t.h); return t; }
    Text& operator+=(const Text& o) { return *this = *this + o; }
    Text mid(u32 from, u32 n = ~0u) const { u32 all = size(); from = min(from, all); return Text(data() + from, min(n, all - from)); }
    int find(const Text& what, u32 from = 0) const {
        u32 n = size(), m = what.size(); const char16_t *s = data(), *w = what.data();
        for (u32 i = from; i + m <= n; ++i) if (!memcmp(s + i, w, 2 * m)) return (int)i;
        return -1;
    }
    int rfind(char16_t c) const { int i = (int)size(); const char16_t* s = data(); while (--i >= 0 && s[i] != c) {} return i; }
    bool starts(const Text& o) const { return size() >= o.size() && !memcmp(data(), o.data(), 2 * o.size()); }
    bool ends(const Text& o) const { u32 n = size(), m = o.size(); return n >= m && !memcmp(data() + n - m, o.data(), 2 * m); }
    Text lower() const { u32 n = size(); const char16_t* s = data(); Text t(s, n); char16_t* w = (char16_t*)t.data(); for (u32 i = 0; i < n; ++i) if (w[i] >= 'A' && w[i] <= 'Z') w[i] += 32; return t; }
    i64 number(i64 otherwise = 0) const {
        const char16_t* s = data(); bool minus = *s == '-'; if (minus) ++s;
        if (*s < '0' || *s > '9') return otherwise;
        i64 v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
        return minus ? -v : v;
    }
};
inline Text operator+(const char16_t* a, const Text& b) { return Text(a) + b; }

template <typename T> struct List {
    T* p = nullptr; u32 n = 0, room = 0;
    List() = default;
    List(const List& o) { for (const T& t : o) add(t); }
    List(List&& o) : p(o.p), n(o.n), room(o.room) { o.p = nullptr; o.n = o.room = 0; }
    ~List() { clear(); operator delete((void*)p); }
    List& operator=(List o) { T* q = p; p = o.p; o.p = q; u32 m = n; n = o.n; o.n = m; m = room; room = o.room; o.room = m; return *this; }
    T* begin() const { return p; }
    T* end() const { return p + n; }
    u32 size() const { return n; }
    T& operator[](u32 i) const { return p[i]; }
    T& last() const { return p[n - 1]; }
    void reserve(u32 want) {
        if (want <= room) return;
        room = max(want, room ? room * 2 : 8); T* q = (T*)operator new(sizeof(T) * (size_t)room);
        for (u32 i = 0; i < n; ++i) { new (q + i) T(move(p[i])); p[i].~T(); }
        operator delete((void*)p); p = q;
    }
    T& add(T t) { reserve(n + 1); return *new (p + n++) T(move(t)); }
    void add(const T* from, u32 count) { reserve(n + count); for (u32 i = 0; i < count; ++i) new (p + n++) T(from[i]); }
    void insert(u32 at, T t) { add(move(t)); for (u32 i = n - 1; i > at; --i) { T x = move(p[i]); p[i] = move(p[i - 1]); p[i - 1] = move(x); } }
    void remove(u32 at) { for (u32 i = at; i + 1 < n; ++i) p[i] = move(p[i + 1]); p[--n].~T(); }
    void cut(u32 to) { while (n > to) p[--n].~T(); }
    void clear() { cut(0); }
};
using Letters = List<char16_t>;
inline Letters& operator<<(Letters& l, const Text& t) { l.add(t.data(), t.size()); return l; }
inline Letters& operator<<(Letters& l, char16_t c) { l.add(c); return l; }
inline Text text_of(const Letters& l) { return Text(l.p, l.n); }

// What went wrong, for a debugger; and for log.txt in the app's folder, where app.hpp sends it.
inline void (*also_say)(const Text&) = nullptr;
inline void say(const Text& t) { OutputDebugStringW((t + u"\n").data()); if (also_say) also_say(t); }
inline Text hex(u64 v, int digits = 8) { char16_t b[16]; for (int i = digits; i--; v >>= 4) b[i] = u"0123456789abcdef"[v & 15]; return Text(b, digits); }

#ifndef base_host
namespace std {
template <typename T> struct initializer_list { const T *p, *q; constexpr const T* begin() const { return p; } constexpr const T* end() const { return q; } constexpr size_t size() const { return (size_t)(q - p); } };
template <typename R, typename...> struct coroutine_traits { using promise_type = typename R::promise_type; };
template <typename P = void> struct coroutine_handle;
template <> struct coroutine_handle<void> {
    void* f = nullptr;
    static coroutine_handle from_address(void* a) { coroutine_handle h; h.f = a; return h; }
    void* address() const { return f; }
    void resume() const { __builtin_coro_resume(f); }
    void destroy() const { __builtin_coro_destroy(f); }
    explicit operator bool() const { return f; }
};
template <typename P> struct coroutine_handle : coroutine_handle<> {
    static coroutine_handle from_address(void* a) { coroutine_handle h; h.f = a; return h; }
    static coroutine_handle from_promise(P& p) { return from_address(__builtin_coro_promise(__builtin_addressof(p), alignof(P), true)); }
    P& promise() const { return *(P*)__builtin_coro_promise(f, alignof(P), false); }
};
struct suspend_never {
    bool await_ready() const noexcept { return true; }
    void await_suspend(coroutine_handle<>) const noexcept {}
    void await_resume() const noexcept {}
};
}
#endif
