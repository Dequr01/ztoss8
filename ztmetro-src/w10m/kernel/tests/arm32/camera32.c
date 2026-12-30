// The cameras for a 32-bit program, as Windows' own Camera is one: our media source is registered for it, too, and loads, and
// the memory with the pictures is where the program can see it. And as Camera does when the user chooses another size of videos:
// the source is started again while it runs, and what was asked for before still comes.
// link: kernelbase.dll combase.dll mfplat.dll
#include "../src/test.h"

typedef struct { u32 camera, width, height, rate; } Wish;
typedef struct { u64 memory; u32 stream, reserved; } Stream;
typedef struct { u64 written; u32 state, reserved; } News;
enum { Start = 0x222208, Wait = 0x22220c, Stop = 0x222210 };

IMPORT HANDLE CreateFileW(const u16*, u32, u32, void*, u32, u32, HANDLE);
IMPORT int DeviceIoControl(HANDLE, u32, const void*, u32, void*, u32, u32*, void*);
IMPORT u32 GetFileAttributesW(const u16*);
IMPORT void Sleep(u32);
IMPORT i32 CoInitializeEx(void*, u32);
IMPORT i32 CoCreateInstance(const GUID*, void*, u32, const GUID*, void**);
IMPORT i32 MFStartup(u32, u32);

static const GUID kSource = {0x2F6A7C1D, 0x8E43, 0x4B52, {0xA0, 0xD9, 0x61, 0xC3, 0x5E, 0x7B, 0x9F, 0x24}};
static const GUID kMediaSource = {0x279A808D, 0xAEC7, 0x40C8, {0x9C, 0x6B, 0xA6, 0xB4, 0x92, 0xC7, 0x8A, 0x66}};

static u32 ask(HANDLE h, u32 what, const void* in, u32 in_size, void* out, u32 out_size) {
    u32 n;
    return DeviceIoControl(h, what, in, in_size, out, out_size, &n, 0) ? 0 : GetLastError();
}

// Media Foundation's objects, by the places of their methods.
#define CALL(o, n, ...) ((i32 (*)(void*, ...))(*(void***)(o))[n])(o, ##__VA_ARGS__)
enum { GetUINT64 = 8, SetString = 25 };                                                       // IMFAttributes
enum { GetEvent = 3, CreateDescriptor = 8, StartSource = 9, Shutdown = 12, Attributes = 13 };  // IMFMediaSourceEx
enum { NewStream = 205, Sample = 213 };
typedef struct { u16 type, reserved[3]; union { void* object; u64 number; }; u64 more; } Variant;

// Starts the source with pictures of this width.
static i32 start_with(void* source, u32 width) {
    static const GUID kFrameSize = {0x1652c33d, 0xd6b2, 0x4012, {0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d}};
    void *all = 0, *stream = 0, *types = 0, *type = 0;
    int selected = 0;
    i32 e = CALL(source, CreateDescriptor, &all);
    if (e >= 0) e = CALL(all, 34, 0, &selected, &stream);
    if (e >= 0) e = CALL(stream, 34, &types);
    for (u32 i = 0; e >= 0; ++i) {
        u64 size = 0;
        e = CALL(types, 5, i, &type);
        if (e < 0 || CALL(type, GetUINT64, &kFrameSize, &size) < 0 || size >> 32 != width) continue;
        const Variant now = {0};
        e = CALL(types, 6, type);
        return e < 0 ? e : CALL(source, StartSource, all, (void*)0, &now);
    }
    return e;
}

static void another_size(void* source) {
    static const GUID kLink = {0x58f0aad8, 0x22bf, 0x4f8a, {0xbb, 0x3d, 0xd2, 0xc4, 0x97, 0x8c, 0x6e, 0x2f}};
    void *attributes = 0, *event = 0, *stream = 0;
    MFStartup(0x20070, 0);
    i32 e = CALL(source, Attributes, &attributes);
    if (e >= 0) e = CALL(attributes, SetString, &kLink, u"\\\\?\\ROOT#PNTCAMERA#0000#{e5323777-f976-4f5b-9b55-b94699c46e44}\\GLOBAL");
    if (e >= 0) e = start_with(source, 640);
    say("it starts: %x\n", e);
    for (int i = 0; e >= 0 && !stream && i < 4; ++i) {
        u32 type = 0;
        Variant v = {0};
        if (CALL(source, GetEvent, 0, &event) < 0 || CALL(event, 33, &type) < 0) break;
        if (type == NewStream && CALL(event, 36, &v) >= 0) stream = v.object;
    }
    if (!stream) return say("  no stream\n");
    for (int i = 0; i < 8; ++i) CALL(stream, 9, (void*)0);
    e = start_with(source, 1280);
    int came = 0;
    u32 bytes = 0;
    for (const u32 since = GetTickCount(); came < 8 && GetTickCount() - since < 3000;) {
        u32 type = 0;
        Variant v = {0};
        if (CALL(stream, GetEvent, 1, &event) < 0) { Sleep(10); continue; }
        if (CALL(event, 33, &type) >= 0 && type == Sample && CALL(event, 36, &v) >= 0) ++came, CALL(v.object, 45, &bytes);
    }
    say("  and with another size: %x; of 8 pictures asked for before %d come, the last of %d bytes\n", e, came, bytes);
    CALL(source, Shutdown);
}

void start(void) {
    if (GetFileAttributesW(u"C:\\Windows\\System32\\pntcamera.dll") == ~0u) { say("skipped: no 32-bit pntcamera.dll\n"); ExitProcess(0); }
    void* source = 0;
    CoInitializeEx(0, 0);
    say("our media source: %x\n", CoCreateInstance(&kSource, 0, 1, &kMediaSource, &source));

    if (source) another_size(source);

    HANDLE h = CreateFileW(u"\\\\.\\PntCamera", 0xC0000000, 3, 0, 3, 0, 0);
    for (u32 camera = 0; camera < 2; ++camera) {
        const Wish w = {camera, 640, 480, 30};
        Stream s = {0};
        const u32 e = ask(h, Start, &w, sizeof w, &s, sizeof s);
        say("camera %d: error %d, its memory: %s\n", camera, e, s.memory && s.memory >> 32 == 0 ? "in reach" : "OUT OF REACH");
        if (e || !s.memory || s.memory >> 32) continue;
        const u8* m = (const u8*)(u32)s.memory;
        News n = {0};
        u64 seen = *(const volatile u64*)(m + 64);
        int good = 0;
        for (int i = 0; i < 50 && good < 10; ++i) {
            if (ask(h, Wait, &seen, 8, &n, sizeof n)) break;
            if (n.written > seen) seen = n.written, ++good;
        }
        // The middle of the upper left quarter: Y, U, V.
        const u8* y = m + 4096 + ((u32)seen & 3) * (4 << 20);
        const u8* uv = y + 640 * 480 + 60 * 640 + 160;
        say("  %d pictures; %d %d %d\n", good, y[120 * 640 + 160], uv[0], uv[1]);
        ask(h, Stop, 0, 0, 0, 0);
    }
    ExitProcess(0);
}
