// ARM32: requests that end after the call that made them. The outcome belongs in the program's OVERLAPPED, whoever waits
// in whatever way; wow64.dll's own status block is on a stack that others use by then.
// link: kernelbase.dll ntdll.dll
#include "arm32.h"
typedef struct { u32 internal, high, offset, offset_high; HANDLE event; } Overlapped;
IMPORT HANDLE CreateNamedPipeW(const u16*, u32, u32, u32, u32, u32, u32, void*);
IMPORT HANDLE CreateFileW(const u16*, u32, u32, void*, u32, u32, HANDLE);
IMPORT int ReadFile(HANDLE, void*, u32, u32*, void*);
IMPORT int ReadFileEx(HANDLE, void*, u32, Overlapped*, void (*)(u32, u32, Overlapped*));
IMPORT int GetOverlappedResult(HANDLE, Overlapped*, u32*, int);
IMPORT int CancelIoEx(HANDLE, Overlapped*);
IMPORT int LockFileEx(HANDLE, u32, u32, u32, u32, Overlapped*);
IMPORT int UnlockFileEx(HANDLE, u32, u32, u32, Overlapped*);
IMPORT int ReadDirectoryChangesW(HANDLE, void*, u32, int, u32, u32*, Overlapped*, void*);
IMPORT int CreateDirectoryW(const u16*, void*);
IMPORT int RemoveDirectoryW(const u16*);
IMPORT int DeleteFileW(const u16*);
IMPORT HANDLE CreateIoCompletionPort(HANDLE, HANDLE, u32, u32);
IMPORT int GetQueuedCompletionStatus(HANDLE, u32*, u32*, Overlapped**, u32);
IMPORT HANDLE CreateEventW(void*, int, int, const u16*);
IMPORT int CloseHandle(HANDLE);
IMPORT HANDLE CreateThread(void*, u32, u32 (*)(void*), void*, u32, u32*);
IMPORT u32 WaitForSingleObject(HANDLE, u32);
IMPORT u32 WaitForSingleObjectEx(HANDLE, u32, int);
IMPORT u32 WaitForMultipleObjectsEx(u32, const HANDLE*, int, u32, int);
IMPORT u32 SleepEx(u32, int);
IMPORT void Sleep(u32);
IMPORT int WaitOnAddress(volatile void*, void*, u32, u32);
IMPORT i32 RegCreateKeyExW(HANDLE, const u16*, u32, u16*, u32, u32, void*, HANDLE*, u32*);
IMPORT i32 RegSetValueExW(HANDLE, const u16*, u32, u32, const void*, u32);
IMPORT i32 RegDeleteKeyExW(HANDLE, const u16*, u32, u32);
IMPORT i32 RegCloseKey(HANDLE);
IMPORT i32 NtNotifyChangeKey(HANDLE, HANDLE, void*, void*, void*, u32, u8, void*, u32, u8);

enum { OVERLAPPED = 0x40000000, PENDING = 997, KEY = 0x1234 };
static HANDLE g_server, g_client;
static char g_in[64];

static HANDLE event(void) { return CreateEventW(0, 1, 0, 0); }
static void reset(Overlapped* o, HANDLE e) { memset(o, 0, sizeof *o); o->event = e; memset(g_in, 0, sizeof g_in); }
// Somebody else ends the request, a little later.
static u32 writer(void* text) {
    u32 n = 0, done;
    while (((char*)text)[n]) ++n;
    Sleep(30);
    WriteFile(g_client, text, n, &done, 0);
    return 0;
}
static HANDLE later(const char* text) { return CreateThread(0, 0, writer, (void*)text, 0, 0); }
static const char* pending(int ok) { return !ok && GetLastError() == PENDING ? "pending" : ok ? "done AT ONCE" : "FAILED"; }
static void joined(HANDLE t) { WaitForSingleObject(t, 5000); CloseHandle(t); }

static u32 g_calls, g_error, g_bytes;
static Overlapped* g_which;
static void routine(u32 error, u32 bytes, Overlapped* o) { ++g_calls, g_error = error, g_bytes = bytes, g_which = o; }

// What the thread does while the request ends: each way of waiting has other frames where the block of wow64.dll was.
static void wait(int how, HANDLE e) {
    switch (how) {
        case 0: WaitForSingleObject(e, 5000); break;
        case 1: Sleep(80); break;
        case 2: WaitForMultipleObjectsEx(1, &e, 0, 5000, 0); break;
        case 3: { HANDLE two[2] = {e, g_server}; WaitForMultipleObjectsEx(2, two, 1, 5000, 0); break; }
        case 4: { u32 x = 0; WaitOnAddress(&x, &x, 4, 80); break; }
        case 5: for (u32 t = GetTickCount(); GetTickCount() - t < 80;) CloseHandle(event()); break;  // calls and calls
    }
}

void start(void) {
    const u16* name = L"\\\\.\\pipe\\io32";
    g_server = CreateNamedPipeW(name, 3 | OVERLAPPED, 0, 1, 4096, 4096, 0, 0);
    g_client = CreateFileW(name, 0xC0000000, 0, 0, 3, 0, 0);
    if (g_server == (HANDLE)-1 || g_client == (HANDLE)-1) say("no pipe: error %d\n", GetLastError()), ExitProcess(1);
    HANDLE e = event(), t;
    Overlapped o;
    u32 n;

    for (int how = 0; how < 6; ++how) {
        reset(&o, e);
        const char* first = pending(ReadFile(g_server, g_in, sizeof g_in, 0, &o));
        t = later("some bytes");
        wait(how, e);
        say("read while waiting in way %d: %s, then status %x, %d bytes \"%s\"\n", how, first, o.internal, o.high, g_in);
        joined(t);
    }

    reset(&o, 0);
    const char* first = pending(ReadFile(g_server, g_in, sizeof g_in, 0, &o));
    t = later("no event");
    n = 0;
    int ok = GetOverlappedResult(g_server, &o, &n, 1);
    say("without an event: %s, then %d, %d bytes \"%s\"\n", first, ok, n, g_in);
    joined(t);

    reset(&o, 0);
    ok = ReadFileEx(g_server, g_in, sizeof g_in, &o, routine);
    t = later("to a routine");
    u32 r = SleepEx(5000, 1);
    say("with a routine: %d, waited %x; called %d times: error %d, %d bytes, %s OVERLAPPED, status %x\n", ok, r, g_calls, g_error, g_bytes,
        g_which == &o ? "the right" : "ANOTHER", o.internal);
    joined(t);

    Overlapped other;
    reset(&other, 0);
    reset(&o, e);
    first = pending(ReadFile(g_server, g_in, sizeof g_in, 0, &o));
    ok = CancelIoEx(g_server, &other);
    say("cancelled: %s; another one %d, error %d", first, ok, ok ? 0 : GetLastError());
    ok = CancelIoEx(g_server, &o);
    r = WaitForSingleObject(e, 1000);
    say("; this one %d, wait %x, status %x\n", ok, r, o.internal);

    // Finished at once: what the program finds has to be right as well.
    reset(&o, e);
    u32 done = 0;
    ok = WriteFile(g_server, "back", 4, &done, &o);
    say("written: %d, status %x, %d bytes\n", ok, o.internal, o.high);

    HANDLE port = CreateIoCompletionPort(g_server, 0, KEY, 0);
    reset(&o, 0);
    first = pending(ReadFile(g_server, g_in, sizeof g_in, 0, &o));
    t = later("to a port");
    u32 bytes = 0, key = 0;
    Overlapped* which = 0;
    ok = GetQueuedCompletionStatus(port, &bytes, &key, &which, 5000);
    say("at a port: %s, then %d, %d bytes, key %x, %s OVERLAPPED, status %x\n", first, ok, bytes, key, which == &o ? "the right" : "ANOTHER", o.internal);
    joined(t);

    CreateDirectoryW(L"C:\\t\\io32.dir", 0);
    HANDLE dir = CreateFileW(L"C:\\t\\io32.dir", 1, 7, 0, 3, 0x02000000 | OVERLAPPED, 0);
    static u32 changes[256];
    reset(&o, e);
    ok = ReadDirectoryChangesW(dir, changes, sizeof changes, 0, 1, 0, &o, 0);
    HANDLE f = CreateFileW(L"C:\\t\\io32.dir\\new.txt", 0xC0000000, 7, 0, 2, OVERLAPPED, 0);
    r = WaitForSingleObject(e, 5000);
    say("a new file: %d, wait %x, status %x, action %d, name \"%S\"\n", ok, r, o.internal, changes[1], (const u16*)&changes[3]);
    reset(&o, e);
    ok = LockFileEx(f, 3, 0, 10, 0, &o);
    say("locked: %d, status %x\n", ok, o.internal);
    HANDLE f2 = CreateFileW(L"C:\\t\\io32.dir\\new.txt", 0xC0000000, 7, 0, 3, OVERLAPPED, 0);
    // Distinct high-64-bit byte-range locks (Office ByteStorageOnFS pattern) must not collide.
    reset(&o, e); o.offset = 0xFFFFEFFCu; o.offset_high = 0xFFFFFFFFu;
    int h1 = LockFileEx(f, 3, 0, 0x1000, 0, &o);       // [EFFC, FFFB]
    reset(&o, e); o.offset = 0xFFFFEFFBu; o.offset_high = 0xFFFFFFFFu;
    int h2 = LockFileEx(f2, 3, 0, 1, 0, &o);           // EFFB (just below)
    reset(&o, e); o.offset = 0xFFFFFFFCu; o.offset_high = 0xFFFFFFFFu;
    int h3 = LockFileEx(f, 3, 0, 1, 0, &o);            // FFFC (just above)
    reset(&o, e); o.offset = 0xFFFFFFFDu; o.offset_high = 0xFFFFFFFFu;
    int h4 = LockFileEx(f2, 3, 0, 1, 0, &o);           // FFFD
    reset(&o, e); o.offset = 0xFFFFFFFBu; o.offset_high = 0xFFFFFFFFu;
    int clash = LockFileEx(f2, 3, 0, 1, 0, &o);        // FFFB (last byte of h1)
    u32 clash_err = clash ? 0 : GetLastError();
    reset(&o, e); o.offset = 0xFFFFEFFCu; o.offset_high = 0xFFFFFFFFu;
    int unl = UnlockFileEx(f, 0, 0x1000, 0, &o);
    reset(&o, e); o.offset = 0xFFFFFFFBu; o.offset_high = 0xFFFFFFFFu;
    int after = LockFileEx(f2, 3, 0, 1, 0, &o);        // FFFB now free
    reset(&o, e); o.offset = 0xFFFFFFFCu; o.offset_high = 0xFFFFFFFFu;
    int still = LockFileEx(f2, 3, 0, 1, 0, &o);        // FFFC still held by f
    u32 still_err = still ? 0 : GetLastError();
    say("high locks: %d %d %d %d; clash %d (%d); unlock %d then %d; other held %d (%d)\n",
        h1, h2, h3, h4, clash, clash_err, unl, after, still, still_err);
    CloseHandle(f2);
    reset(&o, e);
    ok = WriteFile(f, "on the disk", 11, 0, &o);
    say("written to the disk: %d, status %x, %d bytes\n", ok, o.internal, o.high);
    CloseHandle(f);
    reset(&o, e);
    ok = ReadDirectoryChangesW(dir, changes, sizeof changes, 0, 1, 0, &o, 0);
    CloseHandle(dir);
    r = WaitForSingleObject(e, 5000);
    say("directory closed: %d, wait %x, status %x\n", ok, r, o.internal);
    DeleteFileW(L"C:\\t\\io32.dir\\new.txt");
    RemoveDirectoryW(L"C:\\t\\io32.dir");

    // For a key, wow64.dll passes on the address of the program's own block, which has eight bytes. What is behind it is something
    // else: in KERNELBASE.dll the pointer to the user's number and date formats.
    HANDLE k = 0;
    struct { u32 status, information, behind[2]; } b = {1, 1, {0x11111111, 0x22222222}};
    RegCreateKeyExW((HANDLE)0x80000001, L"io32", 0, 0, 1 /*REG_OPTION_VOLATILE*/, 0x20013 /*read, set values*/, 0, &k, 0);
    reset(&o, e);
    r = NtNotifyChangeKey(k, e, 0, 0, &b, 4 /*values*/, 0, 0, 0, 1);
    say("waiting for a key: %x, status %x, behind it %x %x\n", r, b.status, b.behind[0], b.behind[1]);
    RegSetValueExW(k, L"value", 0, 4, &done, 4);
    r = WaitForSingleObject(e, 5000);
    say("the key has changed: wait %x, status %x, behind it %x %x\n", r, b.status, b.behind[0], b.behind[1]);
    RegCloseKey(k);
    RegDeleteKeyExW((HANDLE)0x80000001, L"io32", 0, 0);
    ExitProcess(0);
}
