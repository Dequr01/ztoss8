// What the compiler and <vector> want of a C++ runtime, so that pntd3d.dll needs only kernelbase.dll and ntdll.dll. The
// phone has no kernel32.dll, which the usual runtime is linked with.
#include <stdarg.h>
#include <windows.h>

extern "C" {
__declspec(dllimport) int _vsnprintf(char*, size_t, const char*, va_list);  // ntdll.dll
int vsnprintf(char* to, size_t size, const char* f, va_list a) {
    int n = _vsnprintf(to, size, f, a);
    if (size) to[size - 1] = 0;
    return n;
}
BOOL WINAPI DllMain(HINSTANCE, DWORD, void*) { return TRUE; }
}

static void* allocate(size_t n) {
    void* p = HeapAlloc(GetProcessHeap(), 0, n);
    if (!p) __debugbreak();
    return p;
}
void* operator new(size_t n) { return allocate(n); }
void* operator new[](size_t n) { return allocate(n); }
void operator delete(void* p) noexcept { if (p) HeapFree(GetProcessHeap(), 0, p); }
void operator delete[](void* p) noexcept { if (p) HeapFree(GetProcessHeap(), 0, p); }
void operator delete(void* p, size_t) noexcept { if (p) HeapFree(GetProcessHeap(), 0, p); }

namespace std { inline namespace __1 {
[[noreturn]] void __libcpp_verbose_abort(const char*, ...) noexcept { for (;;) __debugbreak(); }
} }
