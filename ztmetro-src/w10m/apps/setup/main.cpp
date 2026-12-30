// setup.exe is the service W10MApps, which runs for moments only. Windows starts it by three triggers, all of them WNF states:
//   0d83063ea3bd9075  an app was uninstalled          11900b29a3bc5875  AppPreInstaller.exe has installed Windows' own apps
//   418a063ea3bc3875  Start is ready
// It has five jobs, and the first two need neither the fourth nor any app of ours:
// 1. After an uninstallation it has Windows' tile service write down that the app is gone (tiles() below).
// 2. Until it has seen Windows' own apps complete once, it registers those that are missing, and then writes "AppsComplete" into
//    its own key, which the kernel waits for (inbox() below).
// 3. Once Windows' own apps are complete, it upgrades any preinstalled 1.0.* Store stub app ("To use this app, download the
//    latest version") whose offline full bundle lies in C:\Data\SharedData\Provisioning\tempXaps\ (upgrade_stubs() below).
// 4. It registers the apps that lie beside it (C:\Programs\W10M\<package>\AppxManifest.xml) for the phone's user, new ones and
//    newer ones, as packages in development (PackageManager.RegisterPackageAsync), and takes away those that a newer image has
//    no more. While Windows installs its own apps the service ends at once: the number of processes is short then.
//    Only when 2. is done, and there are such apps, does it switch on what they need, developer mode, once (developer_mode() below).
// 5. It sees to it that Windows lists the phone's cameras for apps (cameras() below).
// Windows registers no apps for the system account. So the service only compares the folders with the list of what was done
// (HKEY_CURRENT_USER\Software\W10M\Apps of the phone's user: name = version). If there is something to do, it starts
// "setup.exe update" with that user's token. (A service of the account .\DefApps would need a password, which only Windows'
// own provisioning knows.) An app in the list that is not installed was uninstalled by the user, and does not come back;
// but one whose registration was cut off or failed ("began" behind its version) is registered again.
// setup.exe NAME: registers the folder of that name beside it and says what Windows answers; for development.
// No other folder is ever taken: C:\Programs\W10M belongs to the image, and neither apps nor the user can write there.
#include "winrt.hpp"
#include "files.hpp"
using namespace Windows::Foundation;
using namespace Windows::ApplicationModel;
using namespace Windows::Management::Deployment;
IMPORT HANDLE GetStdHandle(u32);
IMPORT const char16_t* GetCommandLineW();
IMPORT u32 GetModuleFileNameW(void*, char16_t*, u32);
IMPORT HANDLE FindFirstFileW(const char16_t*, void*);
IMPORT int FindNextFileW(HANDLE, void*);
IMPORT int FindClose(HANDLE);
IMPORT void Sleep(u32);
struct ProcessEntry { u32 size, uses, id; u64 heap; u32 module, threads, parent, priority, flags; char16_t name[260]; };
IMPORT HANDLE CreateToolhelp32Snapshot(u32, u32);
IMPORT int Process32FirstW(HANDLE, ProcessEntry*);
IMPORT int Process32NextW(HANDLE, ProcessEntry*);
IMPORT i32 RegGetValueW(void*, const char16_t*, const char16_t*, u32, u32*, void*, u32*);
IMPORT i32 RegSetKeyValueW(void*, const char16_t*, const char16_t*, u32, const void*, u32);
IMPORT i32 RegDeleteKeyValueW(void*, const char16_t*, const char16_t*);
IMPORT i32 RegOpenKeyExW(void*, const char16_t*, u32, u32, void**);
IMPORT i32 RegEnumValueW(void*, u32, char16_t*, u32*, u32*, u32*, void*, u32*);
IMPORT i32 RegCloseKey(void*);
IMPORT i32 RegOpenCurrentUser(u32, void**);
IMPORT int ImpersonateLoggedOnUser(HANDLE);
IMPORT int RevertToSelf();
IMPORT int StartServiceCtrlDispatcherW(const void*);
IMPORT void* RegisterServiceCtrlHandlerExW(const char16_t*, u32 (*)(u32, u32, void*, void*), void*);
IMPORT int SetServiceStatus(void*, const void*);
IMPORT i32 UMgrGetSessionActiveShellUserToken(u32, HANDLE*);
IMPORT i32 NtQueryWnfStateData(const u64*, const void*, const void*, u32*, void*, u32*);
IMPORT i32 RegCreateKeyExW(void*, const char16_t*, u32, char16_t*, u32, u32, void*, void**, u32*);
IMPORT i32 RegSetValueExW(void*, const char16_t*, u32, u32, const void*, u32);
IMPORT u32 GetCurrentProcessId();
IMPORT u64 GetTickCount64();
struct ServiceStatus { u32 type, state, accepts, code, own_code, step, hint; };
IMPORT void* OpenSCManagerW(const char16_t*, const char16_t*, u32);
IMPORT void* OpenServiceW(void*, const char16_t*, u32);
IMPORT int ControlService(void*, u32, ServiceStatus*);
IMPORT int QueryServiceStatus(void*, ServiceStatus*);
IMPORT int CloseServiceHandle(void*);
IMPORT int StartServiceW(void*, u32, const char16_t**);
IMPORT i32 RegEnumKeyExW(void*, u32, char16_t*, u32*, u32*, char16_t*, u32*, void*);
IMPORT u32 CM_Get_Device_Interface_ListW(const void*, const char16_t*, char16_t*, u32, u32);
struct StartupInfo { u32 size; char16_t *reserved, *desktop, *title; u32 x, y, w, h, columns, rows, fill, flags; u16 show, more; void* extra; HANDLE in, out, error; };
struct ProcessInfo { HANDLE process, thread; u32 process_id, thread_id; };
IMPORT int CreateProcessAsUserW(HANDLE, const char16_t*, char16_t*, void*, void*, int, u32, void*, const char16_t*, StartupInfo*, ProcessInfo*);
IMPORT int CreateEnvironmentBlock(void**, HANDLE, int);
IMPORT u32 ExpandEnvironmentStringsW(const char16_t*, char16_t*, u32);
IMPORT u32 WaitForSingleObject(HANDLE, u32);
IMPORT int GetExitCodeProcess(HANDLE, u32*);
IMPORT int CreateDirectoryW(const char16_t*, void*);
IMPORT HANDLE CreateMutexW(void*, int, const char16_t*);
IMPORT int ReleaseMutex(HANDLE);
IMPORT void* CertOpenStore(const char*, u32, void*, u32, const void*);
IMPORT int CertCloseStore(void*, u32);
IMPORT int CertAddEncodedCertificateToStore(void*, u32, const u8*, u32, u32, void*);
IMPORT int CryptStringToBinaryW(const char16_t*, u32, u32, u8*, u32*, u32*, u32*);
IMPORT HRESULT DMProcessConfigXML(const char16_t*, u32, char16_t**);
struct FindData { u32 attributes, times[6], size[2], reserved[2]; char16_t name[260], other[14]; u32 room[3]; };

static const char16_t kPublisher[] = u"CN=W10M", kKnown[] = u"Software\\W10M\\Apps";  // the versions registered so far, by name
// Behind the version: " began" from before a registration until the app is there, then " began 2" when it failed in two starts so far,
// and " failed" (behind the new version) when it did in three: then it is left alone until a newer version comes.
// Only an app without either that Windows does not have was uninstalled by the user.
static const char16_t kBegan[] = u" began", kFailed[] = u" failed";
static void* const kUser = (void*)(i64)(i32)0x80000001;                                // HKEY_CURRENT_USER
static bool console = false;
// Into the kernel's log ("[debug] ..."), which is what comes back from a phone: by the debugger's service that DbgPrint uses. ntdll itself
// only uses it when a kernel debugger is there, else it raises an exception for nobody. Our kernel answers it always (trap.cpp).
static void log(const Text& t) {
    auto b = utf8(Text(u"[apps] ") + t); if (also_say) also_say(Text(u"[apps] ") + t);
    register const void* text asm("x0") = b.p; register u64 size asm("x1") = b.n; register u64 component asm("x2") = 101, level asm("x3") = 0, print asm("x16") = 1;
    asm volatile("brk #0xF002\n brk #0xF000" : "+r"(text) : "r"(size), "r"(component), "r"(level), "r"(print) : "memory");
}
static void tell(const Text& t) { if (!console) { log(t); return; } auto b = utf8(t + u"\r\n"); u32 n; WriteFile(GetStdHandle((u32)-11), b.p, b.n, &n, nullptr); }

struct Version { u16 v[4] = {}; bool operator<(const Version& o) const { for (int i = 0; i < 4; ++i) if (v[i] != o.v[i]) return v[i] < o.v[i]; return false; } };
static Version version(const Text& t) { Version r; u32 from = 0; for (int i = 0; i < 4; ++i) { r.v[i] = (u16)t.mid(from).number(); int dot = t.find(u".", from); if (dot < 0) break; from = (u32)dot + 1; } return r; }
static Text text(const Version& v) { return Text::of(v.v[0]) + u"." + Text::of(v.v[1]) + u"." + Text::of(v.v[2]) + u"." + Text::of(v.v[3]); }
// An attribute of <Identity>, in the manifest that build.py writes.
static Text identity(const Text& manifest, const char16_t* name) {
    int at = manifest.find(u"<Identity "); if (at < 0) return Text();
    Text want = Text(u" ") + name + u"=\""; int from = manifest.find(want, (u32)at); if (from < 0) return Text();
    u32 begin = (u32)from + want.size(); int end = manifest.find(u"\"", begin); return end < 0 ? Text() : manifest.mid(begin, (u32)end - begin);
}
static const HRESULT kNoAnswer = (HRESULT)0x800705B4;  // the time was up: Windows may still be at it
static HRESULT wait(IInspectable* operation) {
    auto info = as<IAsyncInfo>(operation); if (!info) return E_FAIL;
    AsyncStatus s = AsyncStatus::Started; for (int i = 0; i < 1200 && info->get_Status(&s) >= 0 && s == AsyncStatus::Started; ++i) Sleep(100);
    if (s == AsyncStatus::Started) return kNoAnswer;  // its error code says 0 then
    HRESULT hr = E_FAIL; info->get_ErrorCode(&hr); return s == AsyncStatus::Completed ? 0 : hr < 0 ? hr : E_FAIL;
}
static HRESULT do_register_ex(IPackageManager* manager, const Text& folder, DeploymentOptions options, Text* err_out = nullptr) {
    Letters uri; uri << u"file:///"; for (u32 i = 0; i < folder.size(); ++i) uri.add(folder[i] == '\\' ? u'/' : folder[i]);
    uri << u"/AppxManifest.xml"; auto address = ask(statics<IUriRuntimeClassFactory>(u"Windows.Foundation.Uri"), &IUriRuntimeClassFactory::CreateUri, text_of(uri).h);
    auto operation = ask(manager, &IPackageManager::RegisterPackageAsync, address.p, nullptr, options); if (!operation) return E_FAIL;
    HRESULT hr = wait(operation); Ref<IDeploymentResult> result;
    if (hr < 0 && operation->GetResults(result.out()) >= 0 && result) {
        Text err = ask(result, &IDeploymentResult::get_ErrorText);
        if (err.size()) tell(err);
        if (err_out) *err_out = err;
    }
    return hr;
}
static HRESULT do_register(IPackageManager* manager, const Text& folder, DeploymentOptions options) { return do_register_ex(manager, folder, options, nullptr); }
static HRESULT do_add_package_ex(IPackageManager* manager, const Text& file, DeploymentOptions options = (DeploymentOptions)0, Text* err_out = nullptr) {
    Letters uri; uri << u"file:///"; for (u32 i = 0; i < file.size(); ++i) uri.add(file[i] == '\\' ? u'/' : file[i]);
    auto address = ask(statics<IUriRuntimeClassFactory>(u"Windows.Foundation.Uri"), &IUriRuntimeClassFactory::CreateUri, text_of(uri).h);
    auto operation = ask(manager, &IPackageManager::AddPackageAsync, address.p, nullptr, options); if (!operation) return E_FAIL;
    HRESULT hr = wait(operation); Ref<IDeploymentResult> result;
    if (hr < 0 && operation->GetResults(result.out()) >= 0 && result) {
        Text err = ask(result, &IDeploymentResult::get_ErrorText);
        if (err.size()) tell(err);
        if (err_out) *err_out = err;
    }
    return hr;
}
static HRESULT do_add_package(IPackageManager* manager, const Text& file) { return do_add_package_ex(manager, file, (DeploymentOptions)0, nullptr); }
static void note(const Text& name, const Version& v, const Text& more = Text()) { Text t = text(v) + more; RegSetKeyValueW(kUser, kKnown, name.data(), 1, t.data(), 2 * t.size() + 2); }

// What the image has, and what was done so far.
struct App { Text name, folder; Version version; bool began = false, failed = false; u32 tries = 0; };
static Text home() { char16_t self[300]; Text t(self, GetModuleFileNameW(nullptr, self, 300)); return t.mid(0, (u32)t.rfind('\\') + 1); }
static bool there(List<App>& all) {
    Text from = home(); FindData f; HANDLE h = FindFirstFileW((from + u"*").data(), &f); if (h == (HANDLE)-1) return false;
    do {
        if (!(f.attributes & 0x10) || f.name[0] == '.') continue;
        List<u8> b; Text folder = from + f.name; if (!read_file(folder + u"\\AppxManifest.xml", b)) continue;
        Text manifest = from_utf8(b.p, b.n); if (!(identity(manifest, u"Publisher") == kPublisher)) continue;
        all.add(App{identity(manifest, u"Name"), folder, version(identity(manifest, u"Version"))});
    } while (FindNextFileW(h, &f));
    FindClose(h); return true;
}
static void done(void* user, List<App>& all) {
    void* key; if (RegOpenKeyExW(user, kKnown, 0, 1, &key)) return;
    for (u32 i = 0;; ++i) { char16_t name[256], value[64]; u32 n = 256, type, size = sizeof value - 2; if (RegEnumValueW(key, i, name, &n, nullptr, &type, value, &size)) break; value[size / 2] = 0; if (type != 1) continue;
        Text t(value); Version v = version(t); int began = t.find(kBegan);  // a bare 0.0.0.0 is what 1.3.0 left after a failure
        all.add(App{Text(name, n), Text(), v, began >= 0 || !(Version() < v), t.find(kFailed) >= 0, began >= 0 && t.size() > (u32)began + 7 ? (u32)t.mid((u32)began + 7).number() : 0});
    }
    RegCloseKey(key);
}
static App* find(List<App>& all, const Text& name) { for (App& a : all) if (a.name == name) return &a; return nullptr; }
static bool something_to_do(List<App>& image, List<App>& list) {
    for (App& a : image) { App* was = find(list, a.name); if (!was || was->began || was->version < a.version) return true; }
    for (App& a : list) if (!find(image, a.name)) return true;
    return false;
}

static bool first_failure(const Text& name) {  // of this app in this session: the key is gone with it
    void* k = nullptr; u32 seen = 0, size = 4, one = 1; if (RegCreateKeyExW(kUser, u"Software\\W10M\\Failed", 0, nullptr, 1 /*volatile*/, 0xF003F, nullptr, &k, nullptr)) return true;
    RegGetValueW(k, nullptr, name.data(), 0x10 /*DWORD*/, nullptr, &seen, &size); RegSetValueExW(k, name.data(), 0, 4, &one, 4); RegCloseKey(k); return !seen;
}
static void update() {
    List<App> image, list; if (!there(image)) return;
    done(kUser, list); if (!something_to_do(image, list)) return;
    auto manager = create<IPackageManager>(u"Windows.Management.Deployment.PackageManager"); if (!manager) return;
    auto installed = [&](const Text& name) -> Text {  // its full name
        auto all = ask(manager, &IPackageManager::FindPackagesByUserSecurityIdNamePublisher, Text().h, name.h, Text(kPublisher).h); auto it = all ? ask(all, &IIterable<IPackage*>::First) : nullptr;
        return it && ask(it, &IIterator<IPackage*>::get_HasCurrent) ? ask(ask(ask(it, &IIterator<IPackage*>::get_Current), &IPackage::get_Id), &IPackageId::get_FullName) : Text();
    };
    for (App& a : image) {
        App* was = find(list, a.name); if (was && !was->began && !(was->version < a.version)) continue;
        // Missing after a registration that was cut off or failed is not the user's doing.
        if (was && !was->began && !was->failed && !installed(a.name).size()) { note(a.name, a.version); tell(a.name + u" stays away: the user has uninstalled it"); continue; }
        Version old = was ? was->version : Version(); u32 tries = was ? was->tries : 0; auto began = [&] { note(a.name, old, tries ? Text(kBegan) + u" " + Text::of(tries) : Text(kBegan)); }; began();
        HRESULT hr = E_FAIL; Text name = a.name + u" " + text(a.version);
        for (int i = 0; i < 2 && hr < 0 && hr != kNoAnswer; ++i) {  // after a cut at the tile the first try fails and the second succeeds (see inbox())
            hr = do_register(manager, a.folder, DeploymentOptions::DevelopmentMode);
            if (hr >= 0 && installed(a.name).find(Text(u"_") + text(a.version) + u"_") < 0) hr = (HRESULT)0x80070490 /*not found*/;
            tell(name + (hr < 0 ? u" is not registered: " + hex((u32)hr) : Text(u" is registered")));
        }
        if (hr >= 0) { note(a.name, a.version); continue; }
        if (hr == kNoAnswer) { tell(u"Windows has not answered for two minutes: the next start goes on"); return; }  // the others would wait behind it
        if (first_failure(a.name)) ++tries;
        if (tries < 3) { began(); continue; }
        note(a.name, a.version, kFailed); tell(name + u" COULD NOT BE REGISTERED IN THREE STARTS, it is left alone");
    }
    for (App& a : list) {  // the image has it no more: its program is gone, so its entry goes too
        if (find(image, a.name)) continue;
        Text full = installed(a.name); HRESULT hr = full.size() ? wait(ask(manager, &IPackageManager::RemovePackageAsync, full.h)) : 0;
        tell(a.name + u" is no more in the image: " + (full.size() ? hex((u32)hr) : Text(u"it was not installed"))); if (hr >= 0) RegDeleteKeyValueW(kUser, kKnown, a.name.data());
    }
}

// ---- Windows' own apps ----
// If Android ends us while Windows registers one of the apps in C:\Windows\SystemApps, the installer's next try fails over the
// tile that is left of the first ("Adding a tile failed"), and it makes no other: Settings, say, would be gone for good. One
// more try succeeds. Only what is missing is registered, and once: a second registration drops the app's old-style links
// (docs/research/06-provisioning.md 6.3). The ten that a whole installation has; three more folders there are never registered.
// Apps that come as bundles are not touched: they are the Store's, and Windows resumes them itself.
static const char16_t kWindows[] = u"CN=Microsoft Windows, O=Microsoft Corporation, L=Redmond, S=Washington, C=US";
static const struct { const char16_t *folder, *name; } kInbox[] = {
    {u"Microsoft.Windows.SystemSettings_cw5n1h2txyewy", u"2a4e62d8-8809-4787-89f8-69d0f01654fb"}, {u"Microsoft.Windows.FileExplorer_cw5n1h2txyewy", u"c5e2524a-ea46-4f67-841f-6a9465d9d515"},
    {u"Microsoft.Windows.FilePicker_cw5n1h2txyewy", u"1527c705-839a-4832-9118-54d4Bd6a0c89"}, {u"Microsoft.Windows.Cortana_cw5n1h2txyewy", u"Microsoft.Windows.Cortana"},
    {u"Microsoft.LockApp_cw5n1h2txyewy", u"Microsoft.LockApp"}, {u"Microsoft.Windows.AppResolverUX_cw5n1h2txyewy", u"E2A4F912-2574-4A75-9BB0-0D023378592B"},
    {u"Microsoft.AccountsControl_cw5n1h2txyewy", u"Microsoft.AccountsControl"}, {u"Microsoft.BioEnrollment_cw5n1h2txyewy", u"Microsoft.BioEnrollment"},
    {u"Microsoft.Windows.ContentDeliveryManager_cw5n1h2txyewy", u"Microsoft.Windows.ContentDeliveryManager"}, {u"ContactSupport_cw5n1h2txyewy", u"Windows.ContactSupport"}};
enum class Is { There, Missing, Unknown };  // unknown: Windows has not answered; then nothing is registered
static Is look(IPackageManager* manager, const char16_t* name) {
    auto all = ask(manager, &IPackageManager::FindPackagesByUserSecurityIdNamePublisher, Text().h, Text(name).h, Text(kWindows).h); auto it = all ? ask(all, &IIterable<IPackage*>::First) : nullptr;
    bool has = false; return !it || it->get_HasCurrent(&has) < 0 ? Is::Unknown : has ? Is::There : Is::Missing;
}
enum : u32 { kNotAll = 1, kAdded = 2 };
static u32 inbox() {  // as the phone's user: 0, or what of these two is so
    auto manager = create<IPackageManager>(u"Windows.Management.Deployment.PackageManager"); if (!manager) return kNotAll;
    u32 result = 0;
    for (auto& a : kInbox) {
        Text folder = Text(u"C:\\Windows\\SystemApps\\") + a.folder; FindData f; HANDLE h = FindFirstFileW((folder + u"\\AppxManifest.xml").data(), &f); if (h == (HANDLE)-1) continue;
        FindClose(h); Is is = look(manager, a.name);
        for (int i = 0; i < 2 && is == Is::Missing; ++i) {
            HRESULT hr = do_register(manager, folder, (DeploymentOptions)0); is = look(manager, a.name); if (hr == kNoAnswer) i = 2;  // no second one behind it
            tell(Text(u"Windows' own ") + a.folder + u" was missing" + (hr < 0 ? Text(u" and is not registered: ") + hex((u32)hr) : Text(u", it is registered"))); if (is == Is::There) result |= kAdded;
        }
        if (is != Is::There) { result |= kNotAll; tell(Text(u"Windows' own ") + a.folder + (is == Is::Missing ? u" is missing" : u": no answer whether it is there")); }
    }
    return result;
}

static void* service;
static void report(u32 state) { ServiceStatus s{0x10, state, 0, 0, 0, 0, 0}; SetServiceStatus(service, &s); }
static u32 control(u32 what, u32, void*, void*) { return what == 4 ? 0 : 120; }  // it can be asked how it is, nothing else
static bool running(const char16_t* program) {  // another process than this one
    HANDLE h = CreateToolhelp32Snapshot(2 /*processes*/, 0); if (h == (HANDLE)-1) return false;
    ProcessEntry e; e.size = sizeof e; bool is = false;
    for (int more = Process32FirstW(h, &e); more && !is; more = Process32NextW(h, &e)) is = e.id != GetCurrentProcessId() && Text(e.name) == program;
    CloseHandle(h); return is;
}
static bool installing() { return running(u"AppPreInstaller.exe"); }
static u32 published(u64 name, bool* answered = nullptr) {  // how often that state was published in this session
    static u8 data[4096]; u32 stamp = 0, size = sizeof data; i32 e = NtQueryWnfStateData(&name, nullptr, nullptr, &stamp, data, &size);
    bool ok = e >= 0 || e == (i32)0xC0000023; if (answered) *answered = ok; return ok ? stamp : 0;
}
// The program publishes its end a moment before it ends, and that starts this service. So if it has done that, it gets the time
// to end; if not, it is in the middle, and its end starts us again. (Without an answer it gets a few seconds.)
static bool windows_is_busy() {
    for (int i = 0; installing(); ++i) { bool answered; u32 n = published(0x11900B29A3BC5875, &answered); if (i == (n ? 240 : 20) || (answered && !n)) return true; Sleep(250); }
    return false;
}

// ---- an uninstalled app stays away ----
// The tile service (tiledatamodelsvc) keeps the deletion of an app's entry in its memory until something else changes a tile,
// or until it closes its database. If Android ends us before that, the entry comes back at the next start, and it is dead for
// good. So some seconds after the last uninstallation the service is stopped in Windows' own way: it closes the database,
// and Windows starts it again when it is needed. (Start ends with it and is started again as well.)
static bool blind;  // Windows does not answer that question
static u32 uninstalled() { bool answered; u32 n = published(0x0D83063EA3BD9075, &answered); blind = !answered; return n; }
// The stamp that was dealt with, in a key that is gone with the session, as the stamps are.
static void* tiles_key() { void* key = nullptr; RegCreateKeyExW((void*)(i64)(i32)0x80000002, u"SOFTWARE\\W10M\\Tiles", 0, nullptr, 1 /*volatile*/, 0xF003F, nullptr, &key, nullptr); return key; }
static u32 dealt_with() { void* k = tiles_key(); u32 v = 0, size = 4; if (k) { RegGetValueW(k, nullptr, u"Stamp", 0x10 /*DWORD*/, nullptr, &v, &size); RegCloseKey(k); } return v; }
static void deal_with(u32 stamp) { void* k = tiles_key(); if (k) { RegSetValueExW(k, u"Stamp", 0, 4, &stamp, 4); RegCloseKey(k); } }
static void close_tiles() {
    void* manager = OpenSCManagerW(nullptr, nullptr, 1), *s = manager ? OpenServiceW(manager, u"tiledatamodelsvc", 4 | 0x20 /*status, stop*/) : nullptr; ServiceStatus is{}; u64 since = GetTickCount64();
    bool asked = s && ControlService(s, 1 /*stop*/, &is); u32 error = asked ? 0 : GetLastError();
    // It is only asked. If that takes long it is left alone: a service that is killed may leave less than it had.
    // Whoever needs it starts it again at once, so "stopped" may never be seen: it is over when it is no more "stopping".
    bool stopping = false;
    if (asked) for (; QueryServiceStatus(s, &is) && is.state != 1 && GetTickCount64() - since < (stopping ? 10000 : 2000); Sleep(50)) { if (is.state == 3) stopping = true; else if (stopping) { is.state = 1; break; } }
    log(Text(u"the tile service ") + (error == 1062 ? Text(u"does not run") : error ? Text(u"was not stopped, error ") + Text::of(error) : is.state == 1 ? Text(u"has closed its database, after ") + Text::of((i64)(GetTickCount64() - since)) + u" ms" : Text(u"does not stop, it is left alone")));
    if (s) CloseServiceHandle(s); if (manager) CloseServiceHandle(manager);
}
// Without that answer nobody knows why the service was started: 10 s once, and the stop. But the stop starts Start anew, and
// that starts the service again; and at the first start in a session nothing can have been uninstalled yet. So the key keeps
// the time then, and what comes within a minute of it is not taken for an uninstallation.
static void tiles_blindly() {
    auto now = [] { return (u32)(GetTickCount64() / 1000) | 1; }; u32 last = dealt_with(); deal_with(now()); if (!last || now() - last < 60) return;
    for (int i = 0; i < 10; ++i) { Sleep(1000); if (installing()) return; }
    close_tiles(); deal_with(now());
}
static void tiles() {
    u32 seen = uninstalled(); u64 since = GetTickCount64(); if (blind) return tiles_blindly();
    for (int round = 0; round < 3 && seen != dealt_with(); ++round) {  // Start is started anew each time: never without an end
        for (int quiet = 0; quiet < 10; ++quiet) {
            Sleep(1000); if (installing() || GetTickCount64() - since > 300000) return;  // the end of that program starts us again
            u32 n = uninstalled(); if (n != seen || running(u"setup.exe")) seen = n, quiet = -1;  // one more, or our own update
        }
        deal_with(seen); close_tiles(); seen = uninstalled();
    }
}
// "setup.exe WHAT" as the phone's user; nullptr if it does not start.
static HANDLE as_user(HANDLE token, void* environment, const char16_t* what) {
    char16_t self[300], line[1024]; u32 n = GetModuleFileNameW(nullptr, self, 300); self[n] = 0;
    Text command = Text(u"\"") + self + u"\" " + what;
    if (command.size() + 1 > 1024) return nullptr;
    memcpy(line, command.data(), 2 * command.size() + 2);
    StartupInfo s{}; s.size = sizeof s; ProcessInfo p{};
    // While as many processes run as Android allows, the kernel refuses another one (error 1450): a minute after Start is there they are fewer.
    for (int i = 0; i < 12; ++i) {
        if (CreateProcessAsUserW(token, self, line, nullptr, nullptr, 0, 0x400 /*UTF-16*/, environment, nullptr, &s, &p)) { CloseHandle(p.thread); return p.process; }
        log(Text() + what + u" does not start, error " + Text::of(GetLastError())); Sleep(10000); if (windows_is_busy()) break;  // its end starts us again
    }
    return nullptr;
}
// The kernel takes the installation of the apps for finished only when "AppsComplete" is in this key.
static const char16_t kKey[] = u"SYSTEM\\CurrentControlSet\\Services\\W10MApps";
static void* const kMachine = (void*)(i64)(i32)0x80000002;  // HKEY_LOCAL_MACHINE
static u32 number(const char16_t* name) { u32 v = 0, size = 4; return RegGetValueW(kMachine, kKey, name, 0x10 /*DWORD*/, nullptr, &v, &size) ? 0 : v; }
static void number(const char16_t* name, u32 v) { RegSetKeyValueW(kMachine, kKey, name, 4, &v, 4); }
// Its mark for that. Without it an "AppsComplete" is of an earlier image, or the end came just before the mark: look again.
static bool finished() { FindData f; HANDLE h = FindFirstFileW(u"C:\\Windows\\System32\\config\\POCKETNT.APPS", &f); if (h != (HANDLE)-1) FindClose(h); return h != (HANDLE)-1; }
static void check_windows_apps(HANDLE token, void* environment) {
    HANDLE child = as_user(token, environment, u"windows"); if (!child) return;
    u32 result = kNotAll; if (WaitForSingleObject(child, 300000) || !GetExitCodeProcess(child, &result)) result = kNotAll;
    CloseHandle(child); if (result > (kNotAll | kAdded)) result = kNotAll;  // it has crashed
    if (result & kAdded) close_tiles();  // so that the new tile is on the disk as well
    if (result & kNotAll) {  // counted once in a session, and not without an end: an app that Windows never accepts must not hold up everything
        void* k = tiles_key(); u32 seen = 0, size = 4, one = 1; if (k) { RegGetValueW(k, nullptr, u"Checked", 0x10, nullptr, &seen, &size); RegSetValueExW(k, u"Checked", 0, 4, &one, 4); RegCloseKey(k); }
        u32 tries = number(u"AppsTries") + !seen; number(u"AppsTries", tries); log(Text(u"WINDOWS' OWN APPS ARE NOT COMPLETE, start ") + Text::of(tries)); if (tries < 3) return;
    } else log(u"Windows' own apps are all there");
    number(u"AppsTries", 0); number(u"AppsComplete", 1);
}
// ---- developer mode ----
// Our apps are packages in development, which Windows only takes in developer mode (else 80073cff); the profile of the image asks for it.
// But while it is on, Windows' installer also takes a package of its own that it refuses otherwise. So the image leaves the switch
// alone, and it is set here: when Windows' own apps are complete, and only if there are apps of ours. After that it is the user's:
// "off" in Settings is a 0, it stays, and our apps wait then, which is not counted as a failure.
static const char16_t kModeNote[] = u"DeveloperMode";  // in our key, 1: dealt with. No image has this name, so an update leaves it.
static u32 machine(const char16_t* key, const char16_t* name, i32* error = nullptr) { u32 v = 0, size = 4; i32 e = RegGetValueW(kMachine, key, name, 0x10 /*DWORD*/, nullptr, &v, &size); if (error) *error = e; return e ? 0 : v; }
static bool developer_mode() {
    static const char16_t kUnlock[] = u"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock", kSwitch[] = u"AllowDevelopmentWithoutDevLicense";
    i32 e; u32 on = machine(kUnlock, kSwitch, &e), one = 1;
    if (!number(kModeNote)) {
        if (e == 2 /*there is no such value*/) {
            // oobe notes the installer's end a moment after it; without that note it would start it once more, with the switch on.
            for (int i = 0; !machine(u"SOFTWARE\\Microsoft\\Shell\\OOBE", u"AppInstallerCompleted"); ++i) { if (i == 40) { log(u"OOBE HAS NOT NOTED THE END OF WINDOWS' INSTALLER in 10 s: developer mode comes all the same"); break; } Sleep(250); }
            e = RegSetKeyValueW(kMachine, kUnlock, kSwitch, 4, &one, 4); on = !e;
            log(e ? Text(u"developer mode cannot be switched on, error ") + Text::of((i64)e) : Text(u"developer mode is switched on, once, for our apps"));
        } else if (!e) log(on ? u"developer mode is on already" : u"developer mode was switched off before");
        if (!e) number(kModeNote, 1);  // after the switch: an end between the two costs nothing
    }
    if (!on) log(u"developer mode is off: our apps are left as they are");
    return on;
}
// ---- Store stub apps ----
// Preinstalled Store apps that ship an offline full bundle in C:\Data\SharedData\Provisioning\tempXaps\ can still end up
// registered as their 1.0.* HTML stub ("To use this app, download the latest version"):
// - MSN Money, News and Weather bundles are test-signed (MSIT Test CodeSign CA 3), so AppPreInstaller gets 0x80073CFF while
//   AllowAllTrustedApps is off and falls back to their stubs.
// - Drives upgraded from an earlier core image without those bundles in tempXaps keep their 1.0.* Office/Media/Xbox/3D/Wallet stubs.
// Once Windows' own apps are complete we switch on AllowAllTrustedApps once (just as developer_mode() does for our apps) and
// replace any installed 1.0.* stub whose full bundle is on disk. Apps the user uninstalled (no package found) are left alone.
static const char16_t kMicrosoft[] = u"CN=Microsoft Corporation, O=Microsoft Corporation, L=Redmond, S=Washington, C=US";
static const char16_t kTempXaps[] = u"C:\\Data\\SharedData\\Provisioning\\tempXaps\\";
static const struct { const char16_t *name, *bundle; } kStubBundles[] = {
    {u"Microsoft.BingFinance", u"MSNMoney.full.appxbundle"},
    {u"Microsoft.BingNews", u"MSNNews.full.appxbundle"},
    {u"Microsoft.BingWeather", u"MSNWeather.full.appxbundle"},
    {u"Microsoft.Office.Word", u"Microsoft.Office.Word.appxbundle"},
    {u"Microsoft.Office.Excel", u"Microsoft.Office.Excel.appxbundle"},
    {u"Microsoft.Office.PowerPoint", u"Microsoft.Office.PowerPoint.appxbundle"},
    {u"Microsoft.Office.OneNote", u"Microsoft.Office.OneNote.appxbundle"},
    {u"microsoft.windowscommunicationsapps", u"Microsoft.Office.Outlook.appxbundle"},
    {u"Microsoft.ZuneMusic", u"Microsoft.Music.appxbundle"},
    {u"Microsoft.ZuneVideo", u"Microsoft.Video.appxbundle"},
    {u"Microsoft.XboxApp", u"Microsoft.XboxApp.appxbundle"},
    {u"Microsoft.Microsoft3DViewer", u"Microsoft.Microsoft3DViewer.appxbundle"},
    {u"Microsoft.MicrosoftWallet", u"Microsoft.Wallet.appxbundle"},
    {u"Microsoft.Getstarted", u"Microsoft.Getstarted.appxbundle"},
    {u"Microsoft.WindowsMaps", u"Microsoft.WindowsMaps.appxbundle"},
    {u"Microsoft.WindowsCalculator", u"Microsoft.WindowsCalculator.appxbundle"},
    {u"Microsoft.WindowsSoundRecorder", u"Microsoft.SoundRecorder.appxbundle"},
};
enum : u32 { kStubCount = sizeof kStubBundles / sizeof kStubBundles[0], kStubMask = (1u << kStubCount) - 1, kStubUpgraded = 1u << kStubCount, kStubPending = 1u << (kStubCount + 1) };
static bool exists(const Text& path) { FindData f; HANDLE h = FindFirstFileW(path.data(), &f); if (h != (HANDLE)-1) FindClose(h); return h != (HANDLE)-1; }
static u32 available_stubs() {
    u32 mask = 0;
    for (u32 i = 0; i < kStubCount; ++i) if (exists(Text(kTempXaps) + kStubBundles[i].bundle)) mask |= 1u << i;
    return mask;
}
static const char16_t kTrustedNote[] = u"TrustedApps";
static bool trusted_apps() {
    static const char16_t kUnlock[] = u"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock", kSwitch[] = u"AllowAllTrustedApps";
    i32 e; u32 on = machine(kUnlock, kSwitch, &e), one = 1;
    if (!number(kTrustedNote)) {
        if (e == 2 /*there is no such value*/) {
            for (int i = 0; !machine(u"SOFTWARE\\Microsoft\\Shell\\OOBE", u"AppInstallerCompleted"); ++i) { if (i == 40) { log(u"OOBE HAS NOT NOTED THE END OF WINDOWS' INSTALLER in 10 s: sideloading comes all the same"); break; } Sleep(250); }
            e = RegSetKeyValueW(kMachine, kUnlock, kSwitch, 4, &one, 4); on = !e;
            log(e ? Text(u"sideloading cannot be switched on, error ") + Text::of((i64)e) : Text(u"sideloading is switched on, once, for bundled apps"));
        } else if (!e) log(on ? u"sideloading is on already" : u"sideloading was switched off before");
        if (!e) number(kTrustedNote, 1);
    }
    if (!on) log(u"sideloading is off: stub apps are left as they are");
    return on;
}
static u32 stubs() {  // as the phone's user: bitmask of entries handled, plus kStubUpgraded / kStubPending
    auto manager = create<IPackageManager>(u"Windows.Management.Deployment.PackageManager"); if (!manager) return kStubPending;
    u32 done_mask = number(u"StubsMask"), result = 0;
    for (u32 i = 0; i < kStubCount; ++i) {
        if (done_mask & (1u << i)) continue;
        Text file = Text(kTempXaps) + kStubBundles[i].bundle; if (!exists(file)) continue;
        auto all = ask(manager, &IPackageManager::FindPackagesByUserSecurityIdNamePublisher, Text().h, Text(kStubBundles[i].name).h, Text(kMicrosoft).h);
        auto it = all ? ask(all, &IIterable<IPackage*>::First) : nullptr;
        bool has = false;
        if (!it || it->get_HasCurrent(&has) < 0) { result |= kStubPending; continue; }
        bool already_full = false; Text stub_full;
        for (; has; it->MoveNext(&has)) {
            auto pkg = ask(it, &IIterator<IPackage*>::get_Current);
            auto id = pkg ? ask(pkg, &IPackage::get_Id) : Ref<IPackageId>(); if (!id) continue;
            PackageVersion v = ask(id, &IPackageId::get_Version);
            if (v.Major == 1 && v.Minor == 0) stub_full = ask(id, &IPackageId::get_FullName);
            else if (v.Major > 0) already_full = true;
        }
        if (already_full || !stub_full.size()) { result |= 1u << i; continue; }
        tell(Text(u"upgrading stub ") + stub_full + u" from " + kStubBundles[i].bundle);
        HRESULT hr = E_FAIL;
        for (int attempt = 0; attempt < 2 && hr < 0 && hr != kNoAnswer; ++attempt) {
            hr = do_add_package(manager, file);
            if (hr == (HRESULT)0x80073D06 || hr == (HRESULT)0x80073CFF) {
                // Stub has a higher bundle version (Wallet 1.4 > 1.1) or a different signature origin (Store stub vs test-signed MSN full).
                HRESULT hr_rm = wait(ask(manager, &IPackageManager::RemovePackageAsync, stub_full.h));
                if (hr_rm < 0) tell(Text(u"removing stub ") + stub_full + u" gave " + hex((u32)hr_rm));
                hr = do_add_package(manager, file);
            }
            tell(Text(u"stub ") + kStubBundles[i].name + (hr < 0 ? u" upgrade failed: " + hex((u32)hr) : Text(u" upgraded from ") + kStubBundles[i].bundle));
        }
        if (hr >= 0) result |= (1u << i) | kStubUpgraded;
        else { result |= kStubPending; if (hr == kNoAnswer) break; }
    }
    return result;
}
static void upgrade_stubs(HANDLE token, void* environment) {
    u32 have = available_stubs(), done_mask = number(u"StubsMask");
    if (!(have & ~done_mask)) return;
    // Test-signed Microsoft bundles (MSN Money/News/Weather) need both developer mode and sideloading.
    if (!developer_mode() || !trusted_apps()) return;
    HANDLE child = as_user(token, environment, u"stubs"); if (!child) return;
    u32 result = kStubPending; if (WaitForSingleObject(child, 300000) || !GetExitCodeProcess(child, &result)) result = kStubPending;
    CloseHandle(child); if (result > (kStubMask | kStubUpgraded | kStubPending)) result = kStubPending;  // it has crashed
    if (result & kStubUpgraded) close_tiles();
    done_mask |= result & kStubMask; number(u"StubsMask", done_mask);
    if ((result & kStubPending) || (have & ~done_mask)) {
        void* k = tiles_key(); u32 seen = 0, size = 4, one = 1; if (k) { RegGetValueW(k, nullptr, u"StubsChecked", 0x10, nullptr, &seen, &size); RegSetValueExW(k, u"StubsChecked", 0, 4, &one, 4); RegCloseKey(k); }
        u32 tries = number(u"StubsTries") + !seen; number(u"StubsTries", tries);
        log(Text(u"SOME STUB APPS WERE NOT UPGRADED, start ") + Text::of(tries));
        if (tries >= 3) { number(u"StubsTries", 0); number(u"StubsMask", done_mask | have); }
        return;
    }
    number(u"StubsTries", 0);
}
// ---- Microsoft Edge ----
// Native MicrosoftEdge.appx (Flight-signed by Microsoft Development PCA 2014) is present in C:\Programs\CommonFiles\Xaps\.
// Earlier kernels returned 0 for SystemCodeIntegrityInformation (0x67), so AppPreInstaller rejected it with 0x800B010A.
// With CODEINTEGRITY_OPTION_FLIGHTING_ENABLED set, register Microsoft.VCLibs.14.00 + MicrosoftEdge.appx once after AppsComplete
// and set Edge as the default handler for web links on both fresh and existing drives.
static const char16_t kEdgeAppx[] = u"C:\\Programs\\CommonFiles\\Xaps\\MicrosoftEdge.appx";
static const char16_t kVcLibs14[] = u"C:\\Programs\\CommonFiles\\Xaps\\Microsoft.VCLibs.14.00.appx";
enum : u32 { kEdgeOk = 0, kEdgeAdded = 1, kEdgeFailed = 2 };
static u32 edge() {  // as the phone's user
    if (!exists(Text(kEdgeAppx))) return kEdgeOk;
    auto manager = create<IPackageManager>(u"Windows.Management.Deployment.PackageManager"); if (!manager) return kEdgeFailed;
    auto all = ask(manager, &IPackageManager::FindPackagesByUserSecurityIdNamePublisher, Text().h, Text(u"Microsoft.MicrosoftEdge").h, Text(kMicrosoft).h);
    auto it = all ? ask(all, &IIterable<IPackage*>::First) : nullptr;
    bool has = false;
    if (!it || it->get_HasCurrent(&has) < 0) return kEdgeFailed;
    if (has) return kEdgeOk;
    if (exists(Text(kVcLibs14))) {
        HRESULT dep_hr = do_add_package(manager, Text(kVcLibs14));
        if (dep_hr < 0 && dep_hr != (HRESULT)0x80073D06) tell(u"Edge dependency VCLibs 14 gave " + hex((u32)dep_hr));
    }
    HRESULT hr = E_FAIL;
    for (int i = 0; i < 2 && hr < 0 && hr != kNoAnswer; ++i) {
        hr = do_add_package(manager, Text(kEdgeAppx));
        tell(Text(u"Microsoft Edge ") + (hr < 0 ? u"is not registered: " + hex((u32)hr) : Text(u"is registered")));
    }
    return hr >= 0 ? kEdgeAdded : kEdgeFailed;
}
static void set_edge_default() {
    static const char16_t kDef[] = u"SOFTWARE\\Microsoft\\DefaultApplications";
    static const char16_t kFamily[] = u"Microsoft.MicrosoftEdge_8wekyb3d8bbwe";
    for (const char16_t* k : {u"http", u"https", u".htm", u".html", u".pdf"})
        RegSetKeyValueW(kMachine, kDef, k, 1 /*REG_SZ*/, kFamily, sizeof kFamily);
}
static void install_edge(HANDLE token, void* environment) {
    if (number(u"EdgeInstalled") || !exists(Text(kEdgeAppx))) return;
    HANDLE child = as_user(token, environment, u"edge"); if (!child) return;
    u32 result = kEdgeFailed;
    if (WaitForSingleObject(child, 300000) || !GetExitCodeProcess(child, &result)) result = kEdgeFailed;
    CloseHandle(child);
    if (result == kEdgeAdded) {
        close_tiles();
        set_edge_default();
        number(u"EdgeTries", 0);
        number(u"EdgeInstalled", 1);
        return;
    }
    if (result == kEdgeOk) {
        number(u"EdgeTries", 0);
        number(u"EdgeInstalled", 1);
        return;
    }
    void* k = tiles_key(); u32 seen = 0, size = 4, one = 1;
    if (k) { RegGetValueW(k, nullptr, u"EdgeChecked", 0x10, nullptr, &seen, &size); RegSetValueExW(k, u"EdgeChecked", 0, 4, &one, 4); RegCloseKey(k); }
    u32 tries = number(u"EdgeTries") + !seen; number(u"EdgeTries", tries);
    log(Text(u"MICROSOFT EDGE WAS NOT REGISTERED, start ") + Text::of(tries));
    if (tries >= 3) { number(u"EdgeTries", 0); number(u"EdgeInstalled", 1); }
}

// ---- universal sideload queue (APPX / APPXBUNDLE / MSIX / MSIXBUNDLE / XAP / CER) ----
// Android stages packages into C:\Data\Programs\W10MSideload\ and drops key=value .job files into Queue\.
// Status is written atomically to Status\<id>.txt so Android (and the Web Portal) can show live progress.
static const char16_t kSideloadRoot[] = u"C:\\Data\\Programs\\W10MSideload";
static const char16_t kSideloadQueue[] = u"C:\\Data\\Programs\\W10MSideload\\Queue";
static const char16_t kSideloadStatus[] = u"C:\\Data\\Programs\\W10MSideload\\Status";

struct InstallJob {
    Text id, mode, file, loose, deps, loose_deps, cert, pkg_name, pkg_publisher, product_id;
};
static Text sanitize_line(const Text& s) {
    Letters l; l.reserve(s.size());
    for (u32 i = 0; i < s.size(); ++i) {
        char16_t c = s[i];
        l.add((c == '\r' || c == '\n') ? u' ' : c);
    }
    return text_of(l);
}
static void write_job_status(const Text& id, const char16_t* state, const char16_t* step, HRESULT hr, const char16_t* method, const Text& message) {
    if (!id.size()) return;
    CreateDirectoryW(kSideloadRoot, nullptr);
    CreateDirectoryW(kSideloadStatus, nullptr);
    Text body = Text(u"state=") + state + u"\nstep=" + step + u"\nhr=0x" + hex((u32)hr) + u"\nmethod=" + method + u"\nmessage=" + sanitize_line(message) + u"\n";
    auto b = utf8(body);
    write_file(Text(kSideloadStatus) + u"\\" + id + u".txt", b.p, b.n);
}
static bool read_job(const Text& path, InstallJob& j) {
    List<u8> raw; if (!read_file(path, raw)) return false;
    Text txt = from_utf8(raw.p, raw.n);
    u32 pos = 0, n = txt.size();
    while (pos < n) {
        int nl = txt.find(u"\n", pos);
        u32 end = nl < 0 ? n : (u32)nl;
        Text line = txt.mid(pos, end - pos);
        if (line.size() && line[line.size() - 1] == '\r') line = line.mid(0, line.size() - 1);
        pos = nl < 0 ? n : (u32)nl + 1;
        int eq = line.find(u"=");
        if (eq <= 0) continue;
        Text k = line.mid(0, (u32)eq), v = line.mid((u32)eq + 1);
        if (k == u"id") j.id = v;
        else if (k == u"mode") j.mode = v;
        else if (k == u"file") j.file = v;
        else if (k == u"loose") j.loose = v;
        else if (k == u"deps") j.deps = v;
        else if (k == u"loose_deps") j.loose_deps = v;
        else if (k == u"cert") j.cert = v;
        else if (k == u"pkg_name") j.pkg_name = v;
        else if (k == u"pkg_publisher") j.pkg_publisher = v;
        else if (k == u"product_id") j.product_id = v;
    }
    return j.id.size() > 0;
}
static void split_pipe(const Text& s, List<Text>& out) {
    u32 pos = 0, n = s.size();
    while (pos < n) {
        int sep = s.find(u"|", pos);
        u32 end = sep < 0 ? n : (u32)sep;
        if (end > pos) out.add(s.mid(pos, end - pos));
        pos = sep < 0 ? n : (u32)sep + 1;
    }
}
static void ensure_sideload_unlocked() {
    static const char16_t kUnlock[] = u"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AppModelUnlock";
    u32 one = 1, max_apps = 0x7FFFFFFF;
    RegSetKeyValueW(kMachine, kUnlock, u"AllowDevelopmentWithoutDevLicense", 4, &one, 4);
    RegSetKeyValueW(kMachine, kUnlock, u"AllowAllTrustedApps", 4, &one, 4);
    RegSetKeyValueW(kMachine, u"SOFTWARE\\Microsoft\\DeviceReg\\Install", u"MaxUnsignedApp", 4, &max_apps, 4);
}
static HRESULT install_cert_file(const Text& path, Text& err) {
    List<u8> raw;
    if (!read_file(path, raw) || !raw.n) { err = u"Could not read certificate file"; return (HRESULT)0x80070002; }
    List<u8> der;
    const u8* cert_bytes = raw.p;
    u32 cert_len = raw.n;
    // Detect PEM/Base64 text certificates and decode to DER.
    Text maybe = from_utf8(raw.p, min(raw.n, (u32)65536));
    if (maybe.find(u"-----BEGIN") >= 0) {
        u32 need_len = 0;
        if (CryptStringToBinaryW(maybe.data(), maybe.size(), 7 /*CRYPT_STRING_ANY*/, nullptr, &need_len, nullptr, nullptr) && need_len > 0) {
            der.reserve(need_len);
            if (CryptStringToBinaryW(maybe.data(), maybe.size(), 7, der.p, &need_len, nullptr, nullptr)) {
                der.n = need_len;
                cert_bytes = der.p;
                cert_len = der.n;
            }
        }
    }
    bool added_any = false;
    u32 last_err = 0;
    for (const char16_t* store_name : {u"Root", u"TrustedPeople"}) {
        void* store = CertOpenStore((const char*)10 /*CERT_STORE_PROV_SYSTEM_W*/, 0, nullptr, 0x00020000 /*LOCAL_MACHINE*/, store_name);
        if (!store) { last_err = GetLastError(); continue; }
        if (CertAddEncodedCertificateToStore(store, 0x00010001 /*X509 | PKCS7*/, cert_bytes, cert_len, 3 /*REPLACE_EXISTING*/, nullptr)) added_any = true;
        else last_err = GetLastError();
        CertCloseStore(store, 0);
    }
    if (!added_any) {
        err = u"CertAddEncodedCertificateToStore failed, win32 error " + Text::of(last_err);
        return last_err ? (HRESULT)(0x80070000u | (last_err & 0xFFFFu)) : E_FAIL;
    }
    return 0;
}
static Text xml_escape(const Text& s) {
    Letters l; l.reserve(s.size() + 8);
    for (u32 i = 0; i < s.size(); ++i) {
        char16_t c = s[i];
        if (c == '&') l << u"&amp;";
        else if (c == '<') l << u"&lt;";
        else if (c == '>') l << u"&gt;";
        else if (c == '"') l << u"&quot;";
        else l.add(c);
    }
    return text_of(l);
}
static HRESULT install_xap_csp(const Text& file, const Text& product_id, Text& err) {
    Text pid = product_id.size() ? product_id : Text(u"{00000000-0000-0000-0000-000000000000}");
    if (pid.size() && pid[0] != '{') pid = Text(u"{") + pid + u"}";
    Text xml = Text(u"<wap-provisioningdoc><characteristic type=\"AppInstall\"><characteristic type=\"XapPackage\">")
        + u"<parm name=\"ProductID\" value=\"" + xml_escape(pid) + u"\"/>"
        + u"<parm name=\"XapPath\" value=\"" + xml_escape(file) + u"\"/>"
        + u"<parm name=\"InstanceID\" value=\"{00000000-0000-0000-0000-000000000000}\"/>"
        + u"<parm name=\"PayloadID\" value=\"{00000000-0000-0000-0000-000000000000}\"/>"
        + u"</characteristic></characteristic></wap-provisioningdoc>";
    char16_t* out = nullptr;
    HRESULT hr = DMProcessConfigXML(xml.data(), 1 /*CFGFLAG_PROCESS*/, &out);
    if (hr < 0) err = Text(u"DMProcessConfigXML XapPackage failed: 0x") + hex((u32)hr);
    log(Text(u"XAP CSP ") + file + u" -> " + hex((u32)hr));
    return hr;
}
static void remove_existing_package(IPackageManager* manager, const Text& pkg_name, const Text& pkg_publisher) {
    if (!pkg_name.size()) return;
    if (pkg_publisher.size()) {
        auto all = ask(manager, &IPackageManager::FindPackagesByUserSecurityIdNamePublisher, Text().h, pkg_name.h, pkg_publisher.h);
        auto it = all ? ask(all, &IIterable<IPackage*>::First) : nullptr;
        bool has = false;
        if (it && it->get_HasCurrent(&has) >= 0) {
            for (; has; it->MoveNext(&has)) {
                auto pkg = ask(it, &IIterator<IPackage*>::get_Current);
                auto id = pkg ? ask(pkg, &IPackage::get_Id) : Ref<IPackageId>();
                if (!id) continue;
                Text full = ask(id, &IPackageId::get_FullName);
                if (full.size()) {
                    HRESULT r = wait(ask(manager, &IPackageManager::RemovePackageAsync, full.h));
                    tell(Text(u"removed conflicting ") + full + u": " + hex((u32)r));
                }
            }
            return;
        }
    }
    // Publisher changed (e.g. Store -> unsigned/debug): scan user packages by Name.
    auto all = ask(manager, &IPackageManager::FindPackagesByUserSecurityId, Text().h);
    auto it = all ? ask(all, &IIterable<IPackage*>::First) : nullptr;
    bool has = false;
    Text want = pkg_name.lower();
    if (it && it->get_HasCurrent(&has) >= 0) {
        for (; has; it->MoveNext(&has)) {
            auto pkg = ask(it, &IIterator<IPackage*>::get_Current);
            auto id = pkg ? ask(pkg, &IPackage::get_Id) : Ref<IPackageId>();
            if (!id) continue;
            if (ask(id, &IPackageId::get_Name).lower() == want) {
                Text full = ask(id, &IPackageId::get_FullName);
                if (full.size()) {
                    HRESULT r = wait(ask(manager, &IPackageManager::RemovePackageAsync, full.h));
                    tell(Text(u"removed existing ") + full + u": " + hex((u32)r));
                }
            }
        }
    }
}
static bool is_conflict_hr(HRESULT hr) {
    return hr == (HRESULT)0x80073D06 || hr == (HRESULT)0x80073CFB || hr == (HRESULT)0x80073CFF || hr == (HRESULT)0x80073CF6;
}
static u32 install_user_job(const Text& job_path) {  // returns 0=ok, 1=failed, 2=xap_needs_csp
    InstallJob j;
    if (!read_job(job_path, j)) return 1;
    auto manager = create<IPackageManager>(u"Windows.Management.Deployment.PackageManager");
    if (!manager) {
        write_job_status(j.id, u"error", u"init", E_FAIL, u"none", u"Could not create PackageManager");
        return 1;
    }
    const DeploymentOptions kForce = DeploymentOptions::ForceApplicationShutdown;
    const DeploymentOptions kDevForce = (DeploymentOptions)((u32)DeploymentOptions::DevelopmentMode | (u32)DeploymentOptions::ForceApplicationShutdown);
    // 1. Install any declared dependency packages first.
    List<Text> dep_files, dep_dirs;
    split_pipe(j.deps, dep_files);
    split_pipe(j.loose_deps, dep_dirs);
    if (dep_files.n || dep_dirs.n) {
        write_job_status(j.id, u"running", u"installing_deps", 0, u"deps", u"Installing dependency frameworks");
        for (const Text& df : dep_files) {
            if (!exists(df)) continue;
            Text derr;
            HRESULT dhr = do_add_package_ex(manager, df, (DeploymentOptions)0, &derr);
            tell(Text(u"dep ") + df + u" -> " + hex((u32)dhr));
        }
        for (const Text& dd : dep_dirs) {
            if (!exists(dd + u"\\AppxManifest.xml")) continue;
            Text derr;
            HRESULT dhr = do_register_ex(manager, dd, DeploymentOptions::DevelopmentMode, &derr);
            tell(Text(u"loose dep ") + dd + u" -> " + hex((u32)dhr));
        }
    }
    Text err;
    // 2. XAP package: try PackageManager first, signal parent to try DMProcessConfigXML CSP if needed.
    if (j.mode == u"xap") {
        write_job_status(j.id, u"running", u"installing_xap", 0, u"xap_pm", u"Installing XAP via PackageManager");
        HRESULT hr = do_add_package_ex(manager, j.file, kForce, &err);
        if (hr >= 0) {
            write_job_status(j.id, u"done", u"done", 0, u"xap_pm", u"Installed");
            return 0;
        }
        write_job_status(j.id, u"running", u"installing_xap", hr, u"xap_csp", err.size() ? err : Text(u"Retrying via XAP CSP"));
        return 2;
    }
    // 3. Direct loose registration (unsigned / MSIX / clamped MinVersion / dev build).
    if (j.mode == u"loose" && j.loose.size()) {
        write_job_status(j.id, u"running", u"installing_loose", 0, u"loose", u"Registering unpacked package in developer mode");
        HRESULT hr = do_register_ex(manager, j.loose, kDevForce, &err);
        if (hr < 0 && is_conflict_hr(hr) && j.pkg_name.size()) {
            remove_existing_package(manager, j.pkg_name, j.pkg_publisher);
            err = Text();
            hr = do_register_ex(manager, j.loose, kDevForce, &err);
        }
        if (hr >= 0) {
            write_job_status(j.id, u"done", u"done", 0, u"loose", u"Installed");
            return 0;
        }
        write_job_status(j.id, u"error", u"installing_loose", hr, u"loose", err.size() ? err : u"RegisterPackageAsync failed: 0x" + hex((u32)hr));
        return 1;
    }
    // 4. Auto / Package mode: try AddPackageAsync first, then conflict-replace, then loose DevelopmentMode fallback.
    HRESULT hr = E_FAIL;
    if (j.file.size() && exists(j.file)) {
        write_job_status(j.id, u"running", u"installing_package", 0, u"package", u"Installing package");
        hr = do_add_package_ex(manager, j.file, kForce, &err);
        if (hr < 0 && is_conflict_hr(hr) && j.pkg_name.size()) {
            remove_existing_package(manager, j.pkg_name, j.pkg_publisher);
            err = Text();
            hr = do_add_package_ex(manager, j.file, kForce, &err);
        }
        if (hr >= 0) {
            write_job_status(j.id, u"done", u"done", 0, u"package", u"Installed");
            return 0;
        }
    }
    if (j.loose.size() && exists(j.loose + u"\\AppxManifest.xml")) {
        Text pkg_err = err;
        write_job_status(j.id, u"running", u"installing_loose", hr, u"loose", u"Signed install failed, falling back to developer-mode registration");
        err = Text();
        hr = do_register_ex(manager, j.loose, kDevForce, &err);
        if (hr < 0 && is_conflict_hr(hr) && j.pkg_name.size()) {
            remove_existing_package(manager, j.pkg_name, j.pkg_publisher);
            err = Text();
            hr = do_register_ex(manager, j.loose, kDevForce, &err);
        }
        if (hr >= 0) {
            write_job_status(j.id, u"done", u"done", 0, u"loose", u"Installed (developer mode)");
            return 0;
        }
        if (!err.size()) err = pkg_err;
    }
    write_job_status(j.id, u"error", u"installing_package", hr, u"package", err.size() ? err : u"Installation failed: 0x" + hex((u32)hr));
    return 1;
}
static bool has_queued_jobs() {
    FindData f; HANDLE h = FindFirstFileW((Text(kSideloadQueue) + u"\\*.job").data(), &f);
    if (h == (HANDLE)-1) return false;
    FindClose(h);
    return true;
}
static void process_install_queue(HANDLE token, void* environment) {
    if (!has_queued_jobs()) return;
    HANDLE mtx = CreateMutexW(nullptr, 0, u"Local\\W10MInstallQueue");
    if (mtx) WaitForSingleObject(mtx, 120000);
    List<Text> jobs;
    FindData f; HANDLE h = FindFirstFileW((Text(kSideloadQueue) + u"\\*.job").data(), &f);
    if (h != (HANDLE)-1) {
        do {
            if (!(f.attributes & 0x10)) jobs.add(Text(kSideloadQueue) + u"\\" + f.name);
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    if (jobs.n) ensure_sideload_unlocked();
    bool any_installed = false;
    for (const Text& job_path : jobs) {
        InstallJob j;
        if (!read_job(job_path, j)) { DeleteFileW(job_path.data()); continue; }
        log(Text(u"sideload job ") + j.id + u" mode=" + j.mode);
        // Install certificate as SYSTEM if this is a cert job or carries a sidecar cert.
        if (j.cert.size() && exists(j.cert)) {
            write_job_status(j.id, u"running", u"installing_cert", 0, u"cert", u"Installing certificate to Trusted Root");
            Text cerr;
            HRESULT chr = install_cert_file(j.cert, cerr);
            if (j.mode == u"cert") {
                write_job_status(j.id, chr >= 0 ? u"done" : u"error", u"done", chr, u"cert", chr >= 0 ? Text(u"Certificate installed") : cerr);
                DeleteFileW(job_path.data());
                continue;
            }
            if (chr < 0) log(Text(u"sidecar cert failed: ") + cerr);
        } else if (j.mode == u"cert") {
            write_job_status(j.id, u"error", u"installing_cert", (HRESULT)0x80070002, u"cert", u"Certificate file not found");
            DeleteFileW(job_path.data());
            continue;
        }
        // Run PackageManager step as the phone's user.
        Text arg = Text(u"install-user \"") + job_path + u"\"";
        HANDLE child = as_user(token, environment, arg.data());
        u32 code = 1;
        if (child) {
            if (WaitForSingleObject(child, 300000) || !GetExitCodeProcess(child, &code)) code = 1;
            CloseHandle(child);
        } else {
            write_job_status(j.id, u"error", u"init", E_FAIL, u"none", u"Could not start installer in user session");
        }
        if (code == 2 && j.mode == u"xap") {
            // Fallback to AppInstallCSP XapPackage as SYSTEM.
            Text xerr;
            HRESULT xhr = install_xap_csp(j.file, j.product_id, xerr);
            if (xhr >= 0) {
                write_job_status(j.id, u"done", u"done", 0, u"xap_csp", u"Installed (XAP CSP)");
                code = 0;
            } else {
                write_job_status(j.id, u"error", u"installing_xap", xhr, u"xap_csp", xerr);
            }
        }
        if (code == 0) any_installed = true;
        DeleteFileW(job_path.data());
    }
    if (any_installed) close_tiles();
    if (mtx) { ReleaseMutex(mtx); CloseHandle(mtx); }
}
// ---- cameras ----
// Apps find a camera's pictures (MediaCapture.FrameSources) in a list that only Windows' service FrameServer writes, when it starts.
// It is started by the first program that reaches a camera through it; ours are reached directly (kernel, camera_registry()), so on a
// drive where it never ran an app finds a camera without any pictures. Here it is started once if a camera is missing in the list.
// It ends by itself when nobody needs it, and what it wrote stays.
static bool same(const char16_t* a, const char16_t* b) { auto low = [](char16_t c) { return c >= 'A' && c <= 'Z' ? (char16_t)(c + 32) : c; }; for (; *a && low(*a) == low(*b); ++a, ++b) {} return !*a && !*b; }
static u32 unlisted_cameras() {
    static const u8 kCameras[16] = {0x77, 0x37, 0x32, 0xE5, 0x76, 0xF9, 0x5B, 0x4F, 0x9B, 0x55, 0xB9, 0x46, 0x99, 0xC4, 0x6E, 0x44};  // KSCATEGORY_VIDEO_CAMERA
    static char16_t names[2048]; names[0] = names[1] = 0; if (CM_Get_Device_Interface_ListW(kCameras, nullptr, names, 2048, 0 /*present ones*/)) return 0;
    void* list = nullptr; RegOpenKeyExW(kMachine, u"SOFTWARE\\Microsoft\\Windows Media Foundation\\FrameServer\\SensorGroups", 0, 0x20019, &list); u32 missing = 0;
    for (const char16_t* c = names; *c; c += Text(c).size() + 1) {
        bool found = false; char16_t group[256], device[300]; u32 n = 256;
        for (u32 i = 0; list && !found && !RegEnumKeyExW(list, i, group, &n, nullptr, nullptr, nullptr, nullptr); ++i, n = 256) { u32 size = sizeof device; found = !RegGetValueW(list, group, u"Device0", 2 /*text*/, nullptr, device, &size) && same(device, c); }
        missing += !found;
    }
    if (list) RegCloseKey(list); return missing;
}
static bool cameras(int tries) {
    u32 missing = unlisted_cameras(); if (!missing) return true;
    for (int i = 0; i < tries; ++i) {
        if (i) Sleep(10000);  // no process more is allowed just now, for one
        void* manager = OpenSCManagerW(nullptr, nullptr, 1), *s = manager ? OpenServiceW(manager, u"FrameServer", 0x10 /*start*/) : nullptr;
        u32 error = s && StartServiceW(s, 0, nullptr) ? 0 : GetLastError(); if (s) CloseServiceHandle(s); if (manager) CloseServiceHandle(manager);
        u64 since = GetTickCount64(); while ((!error || error == 1056 /*it runs*/) && (missing = unlisted_cameras()) && GetTickCount64() - since < 15000) Sleep(200);
        if (!missing) { log(Text(u"Windows has listed the cameras for apps, after ") + Text::of((i64)(GetTickCount64() - since)) + u" ms"); return true; }
        log(Text::of((i64)missing) + u" CAMERAS ARE NOT LISTED FOR APPS, FrameServer: error " + Text::of((i64)error));
    }
    return false;
}
static void service_main(u32, char16_t**) {
    service = RegisterServiceCtrlHandlerExW(u"W10MApps", control, nullptr); if (!service) return;
    if (number(u"AppsComplete") && !finished()) number(u"AppsComplete", 0);
    report(4); if (windows_is_busy()) { report(1); return; }  // its end starts this service again
    const bool listed = cameras(1); tiles();
    List<App> image, list; there(image); HANDLE token = nullptr;
    for (int i = 0; i < 120 && UMgrGetSessionActiveShellUserToken(0, &token) < 0; ++i) Sleep(5000);  // until the user is there
    void *user = nullptr, *environment = nullptr; if (token) CreateEnvironmentBlock(&environment, token, 0);
    if (token && !number(u"AppsComplete") && !windows_is_busy()) check_windows_apps(token, environment);
    if (token && number(u"AppsComplete") && !windows_is_busy()) {
        upgrade_stubs(token, environment);
        install_edge(token, environment);
    }
    bool work = false;
    if (token && ImpersonateLoggedOnUser(token)) { bool open = !RegOpenCurrentUser(0x20019 /*KEY_READ*/, &user); RevertToSelf(); if (open) { done(user, list); work = image.n || list.n; RegCloseKey(user); } }
    // An updated drive may have all our apps already but no switch any more, because it came with its former image.
    bool todo = work && something_to_do(image, list), mode = work && image.n && (todo || !number(kModeNote));
    if ((todo || mode) && number(u"AppsComplete") && !windows_is_busy() && (!mode || developer_mode()) && todo) if (HANDLE child = as_user(token, environment, u"update")) CloseHandle(child);
    if (token && number(u"AppsComplete") && !windows_is_busy()) process_install_queue(token, environment);
    if (token) CloseHandle(token);
    if (!listed) cameras(6);
    report(1);
}
extern "C" void start() {
    const char16_t* p = GetCommandLineW(); bool quoted = *p == '"';
    if (quoted) { do ++p; while (*p && *p != '"'); if (*p) ++p; } else while (*p && *p != ' ') ++p;
    while (*p == ' ') ++p;
    if (!*p) { struct { const char16_t* name; void (*run)(u32, char16_t**); } table[2] = {{u"W10MApps", service_main}, {nullptr, nullptr}}; ExitProcess(!StartServiceCtrlDispatcherW(table)); }
    Text cmd(p);
    if (cmd == u"install-queue") {
        HANDLE token = nullptr;
        for (int i = 0; i < 60 && UMgrGetSessionActiveShellUserToken(0, &token) < 0; ++i) Sleep(1000);
        void* environment = nullptr;
        if (token) {
            CreateEnvironmentBlock(&environment, token, 0);
            process_install_queue(token, environment);
            CloseHandle(token);
        }
        ExitProcess(token ? 0 : 1);
    }
    need(RoInitialize(1));
    if (cmd == u"update" || cmd == u"windows" || cmd == u"stubs" || cmd == u"edge") {
        also_say = [](const Text& t) { static char16_t path[300]; if (!*path) ExpandEnvironmentStringsW(u"%LOCALAPPDATA%\\W10MApps.txt", path, 300); append_line(path, t); };
        if (cmd == u"windows") ExitProcess(inbox());
        if (cmd == u"stubs") ExitProcess(stubs());
        if (cmd == u"edge") ExitProcess(edge());
        update(); ExitProcess(0);
    }
    if (cmd.starts(u"install-user ")) {
        also_say = [](const Text& t) { static char16_t path[300]; if (!*path) ExpandEnvironmentStringsW(u"%LOCALAPPDATA%\\W10MApps.txt", path, 300); append_line(path, t); };
        Text jp = cmd.mid(13);
        while (jp.size() && jp[0] == ' ') jp = jp.mid(1);
        if (jp.size() >= 2 && jp[0] == '"' && jp[jp.size() - 1] == '"') jp = jp.mid(1, jp.size() - 2);
        ExitProcess(install_user_job(jp));
    }
    console = true;
    List<App> image; there(image); App* a = find(image, cmd); if (!a) { tell(Text(u"no such folder here: ") + p); ExitProcess(2); }
    HRESULT hr = do_register(create<IPackageManager>(u"Windows.Management.Deployment.PackageManager"), a->folder, (DeploymentOptions)(1 | 2)); if (hr >= 0) note(a->name, a->version);
    tell(u"result " + hex((u32)hr)); ExitProcess(hr < 0);
}
