// ARM32: a program that is linked with kernel32.dll and version.dll instead of the API sets, as most desktop code is. The phone
// has such DLLs for 64-bit programs only; ours for the others are in SysArm32\forwarders (driver/forwarders), and little but
// forwards. So every single one is asked for, by its name and by its number, and has to lead to a function.
// link: forwarders/kernel32.dll forwarders/version.dll kernelbase.dll
#include "arm32.h"
IMPORT int lstrlenW(const u16*);   // kernel32
IMPORT u32 GetFileVersionInfoSizeW(const u16*, u32*);  // version
IMPORT int GetFileVersionInfoW(const u16*, u32, u32, void*);
IMPORT int SetProcessDEPPolicy(u32);  // kernel32, where the phone's own does nothing but return 0
IMPORT int VerQueryValueW(const void*, const u16*, void**, u32*);
IMPORT HANDLE LoadLibraryExW(const u16*, HANDLE, u32);
IMPORT void* GetProcAddress(HANDLE, const char*);
IMPORT HANDLE GetModuleHandleW(const u16*);

static const u16* const all[] = {u"advapi32", u"comctl32", u"comdlg32", u"gdi32", u"kernel32", u"ole32", u"psapi", u"secur32", u"setupapi",
                                 u"shell32", u"shlwapi", u"tdh", u"user32", u"version", u"winmm", u"wtsapi32", u"xinput1_4"};

static void walk(const u16* name) {
    u16 path[80] = u"C:\\Windows\\SysArm32\\forwarders\\";
    u32 n = 0, lost = 0, unlike = 0;
    while (path[n]) ++n;
    for (const u16* p = name; *p;) path[n++] = *p++;
    for (const u16* p = u".dll"; *p;) path[n++] = *p++;
    path[n] = 0;
    // gdi32, shlwapi and user32 are in SysArm32 as well, and come from there: ours lead to those, which are loaded first here.
    LoadLibraryExW(path + 31, 0, 0);
    u8* m = LoadLibraryExW(path, 0, 0);
    if (!m) { say("%S: not loaded, %d\n", name, GetLastError()); return; }
    const u8* h = m + *(u32*)(m + 0x3c);
    const u32 at = *(u32*)(h + 0x78);
    if (!at) { say("%S: no exports\n", name); return; }
    const u32* e = (u32*)(m + at);
    const u32 base = e[4], functions = e[5], names = e[6];
    for (u32 i = 0; i < names; ++i) {
        const char* s = (char*)m + ((u32*)(m + e[8]))[i];
        const u32 number = base + ((u16*)(m + e[9]))[i];
        void* f = GetProcAddress((HANDLE)m, s);
        if (!f) { ++lost; if (lost < 5) say("  %s leads nowhere, %d\n", s, GetLastError()); }
        if (f != GetProcAddress((HANDLE)m, (char*)number)) ++unlike;
    }
    u32 there = 0;
    for (u32 i = 0; i < functions; ++i) there += ((u32*)(m + e[7]))[i] != 0;
    say("%S: %d functions, %d names, %d lead nowhere, %d differ by number\n", name, there, names, lost, unlike);
}

void start(void) {
    say("a string of %d\n", lstrlenW(u"kernel32"));
    static const u16 file[] = u"C:\\Windows\\SysArm32\\forwarders\\kernel32.dll";
    static u8 block[4096];
    u32 size = GetFileVersionInfoSizeW(file, 0), length = 0;
    u16* who = 0;
    say("version: %d\n", size && size <= sizeof block && GetFileVersionInfoW(file, 0, size, block) &&
                         VerQueryValueW(block, u"\\StringFileInfo\\040904B0\\CompanyName", (void**)&who, &length));
    say("made by %S\n", who);
    say("the same function: %d\n", GetProcAddress(GetModuleHandleW(u"kernel32.dll"), "CreateFileW") == GetProcAddress(GetModuleHandleW(u"kernelbase.dll"), "CreateFileW"));
    say("a constant: %d\n", SetProcessDEPPolicy(1));
    const HANDLE kernel32 = GetModuleHandleW(u"kernel32.dll");
    say("an inferred one: %d\n", GetProcAddress(kernel32, "__C_specific_handler") == GetProcAddress(GetModuleHandleW(u"ntdll.dll"), "__C_specific_handler"));
    const void* none = GetProcAddress(kernel32, "BeginUpdateResourceQ");
    say("one that is not there: %d, %d\n", none != 0, GetLastError());
    for (u32 i = 0; i < sizeof all / sizeof *all; ++i) walk(all[i]);
    ExitProcess(0);
}
