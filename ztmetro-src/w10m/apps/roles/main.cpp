// roles.exe: a test. Who may do what with C:\Programs\W10M: the one who runs it, and an app container of theirs (the one of
// Calculator+). Every try leaves things as they were. "yes" for writing is right for the system account only.
#include "winrt.hpp"
#include "files.hpp"
IMPORT HANDLE GetStdHandle(u32);
IMPORT HANDLE CreateFileW(const char16_t*, u32, u32, void*, u32, u32, HANDLE);
IMPORT int CreateDirectoryW(const char16_t*, void*);
IMPORT int RemoveDirectoryW(const char16_t*);
IMPORT int OpenProcessToken(HANDLE, u32, HANDLE*);
IMPORT int DuplicateTokenEx(HANDLE, u32, void*, u32, u32, HANDLE*);
IMPORT int SetThreadToken(HANDLE*, HANDLE);
IMPORT int GetTokenInformation(HANDLE, u32, void*, u32, u32*);
IMPORT i32 NtCreateLowBoxToken(HANDLE*, HANDLE, u32, void*, const void*, u32, void*, u32, void*);
IMPORT i32 DeriveAppContainerSidFromAppContainerName(const char16_t*, void**);
static void tell(const Text& t) { auto b = utf8(t + u"\r\n"); u32 n; WriteFile(GetStdHandle((u32)-11), b.p, b.n, &n, nullptr); }
static const char16_t kDir[] = u"C:\\Programs\\W10M";
static void answer(const char16_t* what, bool yes) { u32 e = yes ? 0 : GetLastError(); tell(Text(u"  ") + what + (yes ? Text(u": yes") : u": no, error " + Text::of(e))); }
static bool opens(const Text& path, u32 access, u32 how = 3, u32 flags = 0x02000000) {  // OPEN_EXISTING, BACKUP_SEMANTICS for directories
    HANDLE h = CreateFileW(path.data(), access, 7, nullptr, how, flags, nullptr); if (h == (HANDLE)-1) return false; CloseHandle(h); return true;
}
static void tries() {
    const Text kHome = Text(kDir) + u"\\", kApp = kHome + u"W10M.Calculator";
    answer(u"read setup.exe", opens(kHome + u"setup.exe", 0x80000000)); answer(u"run calculator.exe", opens(kApp + u"\\calculator.exe", 0x20000000));
    answer(u"write to setup.exe", opens(kHome + u"setup.exe", 0x40000000)); answer(u"append to setup.exe", opens(kHome + u"setup.exe", 4)); answer(u"delete or rename setup.exe", opens(kHome + u"setup.exe", 0x10000));
    answer(u"change who may what: setup.exe", opens(kHome + u"setup.exe", 0x40000)); answer(u"take setup.exe over", opens(kHome + u"setup.exe", 0x80000)); answer(u"write to an AppxManifest.xml", opens(kApp + u"\\AppxManifest.xml", 0x40000000));
    answer(u"delete or rename an app's folder", opens(kApp, 0x10000)); answer(u"change who may what: W10M", opens(Text(kDir), 0x40000));
    answer(u"delete or rename W10M", opens(Text(kDir), 0x10000)); answer(u"a new file in W10M", opens(kHome + u"new.txt", 0x40000000, 1, 0x04000000)); answer(u"a new file in an app's folder", opens(kApp + u"\\new.txt", 0x40000000, 1, 0x04000000));
    bool made = CreateDirectoryW((kHome + u"W10M.New").data(), nullptr); answer(u"a new folder in W10M", made); if (made) RemoveDirectoryW((kHome + u"W10M.New").data());
}
extern "C" void start() {
    HANDLE mine = nullptr, box = nullptr, acting = nullptr; void* package = nullptr; u32 is = 0, n;
    tell(u"as the one who runs it"); tries();
    if (!OpenProcessToken((HANDLE)-1, 0x2000000, &mine)) { answer(u"own token", false); ExitProcess(1); }
    HRESULT hr = DeriveAppContainerSidFromAppContainerName(u"W10M.Calculator_rsp95p9r8zdam", &package); if (hr < 0) { tell(u"no container: " + hex((u32)hr)); ExitProcess(1); }
    i32 s = NtCreateLowBoxToken(&box, mine, 0x2000000, nullptr, package, 0, nullptr, 0, nullptr); if (s) { tell(u"no container: " + hex((u32)s)); ExitProcess(1); }
    if (!DuplicateTokenEx(box, 0x2000000, nullptr, 2, 2, &acting) || !SetThreadToken(nullptr, acting)) { answer(u"acting as a container", false); ExitProcess(1); }
    SetThreadToken(nullptr, nullptr); GetTokenInformation(acting, 29 /*TokenIsAppContainer*/, &is, 4, &n); tell(Text(u"as an app container of theirs (") + Text::of(is) + u")");
    SetThreadToken(nullptr, acting); tries(); SetThreadToken(nullptr, nullptr); ExitProcess(0);
}
