// ARM32: a port of a 32-bit program, both ends in it. The handle that the server gets has four bytes, not eight. And
// memory that goes along with messages, as RPC sends what is longer than a page: the program must be able to reach it.
// link: ntdll.dll kernelbase.dll
#include "arm32.h"
typedef struct { u16 bytes, room; const u16* text; } Text;
typedef struct { u32 size; HANDLE root; const Text* name; u32 flags; void *security, *quality; } Object;
typedef struct { u32 flags, quality[3]; u32 max_message, pool, sections, views, total, duplicates, reserved; } Attributes;
typedef struct { u16 data, total, type, info; u32 process, thread, id, callback; u32 word; } Message;
IMPORT i32 NtAlpcCreatePort(HANDLE*, const Object*, const Attributes*);
IMPORT i32 NtAlpcConnectPort(HANDLE*, const Text*, const Object*, const Attributes*, u32, void*, Message*, u32*, void*, void*, void*);
IMPORT i32 NtAlpcAcceptConnectPort(HANDLE*, HANDLE, u32, void*, const Attributes*, void*, Message*, void*, u32);
IMPORT i32 NtAlpcSendWaitReceivePort(HANDLE, u32, Message*, void*, Message*, u32*, void*, void*);
IMPORT i32 NtAlpcCreatePortSection(HANDLE, u32, HANDLE, u32, HANDLE*, u32*);
IMPORT i32 NtAlpcCreateSectionView(HANDLE, u32, void*);
IMPORT i32 NtAlpcDeleteSectionView(HANDLE, u32, void*);
IMPORT i32 NtClose(HANDLE);
IMPORT HANDLE CreateThread(void*, u32, u32 (*)(void*), void*, u32, u32*);
IMPORT u32 WaitForSingleObject(HANDLE, u32);

enum { kRequest = 0x20000, kSent = 0x10000 };
static const u16 path[] = u"\\RPC Control\\port32";
static const Text name = {sizeof path - 2, sizeof path, path};
static const Attributes attributes = {0, {12, 2, 0x101}, 0x100, 0, 0x10000, 1 << 20, 1 << 20, 1 << 20, 0};
static HANDLE port;
static i32 accepted = 1;
static struct { u32 before; HANDLE there; u32 behind; } mine = {0x11111111, 0, 0x22222222};

// Views: 1200 of 2 MB each way are more than there is room for, unless they are taken away again
typedef struct { u32 allocated, valid, flags; HANDLE section; u8* base; u32 size; } View;
enum { kView = 0x40000000, kSize = 2 << 20, kRounds = 1200, kYoursIsDone = 0x10000, kMineGoes = 0x20000 };
static HANDLE section;
static u32 wrong;
static View make(HANDLE to, u32 word) {
    View v = {kView, kView, 0, section, 0, kSize};
    const i32 s = NtAlpcCreateSectionView(to, 0, &v.flags);
    if (s < 0 && !wrong++) say("no view: %x in round %d\n", s, word);
    if (s >= 0) *(u32*)v.base = word, *(u32*)(v.base + kSize - 4) = ~word;
    return v;
}
static void look(const View* v, u32 word) {
    const int good = v->valid & kView && v->size == kSize && *(u32*)v->base == word && *(u32*)(v->base + kSize - 4) == ~word;
    if (!good && !wrong++) say("a view of %x bytes (%x) has something else in it in round %d\n", v->size, v->valid, word);
}

static u32 serve(void* unused) {
    union { Message m; u8 room[0x100]; } in;
    for (;;) {
        u32 size = sizeof in;
        View got = {kView};
        i32 s = NtAlpcSendWaitReceivePort(port, 0, 0, 0, &in.m, &size, &got, 0);
        if (s) { say("the server receives: %x\n", s); return 1; }
        const u32 type = in.m.type & 0xFF;
        if (type == 10) {
            s = NtAlpcAcceptConnectPort(&mine.there, port, 0, 0, 0, (void*)0x1234, &in.m, 0, 1);
            accepted = s;
        } else if (type == 1) {
            Message out = {4, sizeof out, 0, 0, 0, 0, in.m.id, 0, in.m.word + 1};
            View v = {kView, 0};
            if (got.valid & kView) look(&got, in.m.word), v = make(port, in.m.word + 1), v.flags = kYoursIsDone | kMineGoes;
            if ((s = NtAlpcSendWaitReceivePort(port, 1, &out, &v, 0, 0, 0, 0))) say("the server answers: %x\n", s);
            if (in.m.word == kRounds) return 0;
        }
    }
}

void start(void) {
    const Object o = {sizeof o, 0, &name, 0x40, 0, 0};
    i32 s = NtAlpcCreatePort(&port, &o, &attributes);
    say("created: %x\n", s);
    HANDLE t = CreateThread(0, 0, serve, 0, 0, 0), client = 0;
    s = NtAlpcConnectPort(&client, &name, 0, &attributes, kRequest, 0, 0, 0, 0, 0, 0);
    say("connected: %x\n", s);
    Message ask = {4, sizeof ask, 0, 0, 0, 0, 0, 0, 41};
    union { Message m; u8 room[0x100]; } back;
    u32 size = sizeof back;
    s = NtAlpcSendWaitReceivePort(client, kRequest, &ask, 0, &back.m, &size, 0, 0);
    say("asked: %x\n", s);
    say("the answer: %x\n", back.m.word);
    u32 actual;
    say("a section: %x\n", NtAlpcCreatePortSection(client, 0, 0, kSize, &section, &actual));
    for (u32 n = 1; n <= kRounds; ++n) {
        Message m = {4, sizeof m, 0, 0, 0, 0, 0, 0, n};
        View v = make(client, n), got = {kView};
        v.flags = kMineGoes;
        size = sizeof back;
        s = NtAlpcSendWaitReceivePort(client, kRequest, &m, &v, &back.m, &size, &got, 0);
        if (s && !wrong++) say("asked with a view: %x in round %d\n", s, n);
        look(&got, n + 1);
        if ((s = NtAlpcDeleteSectionView(client, 0, got.base)) && !wrong++) say("given back: %x\n", s);
    }
    say("%d views there and back, wrong: %d\n", kRounds, wrong);
    say("the server is done: %x\n", WaitForSingleObject(t, 5000));
    say("accepted: %x\n", accepted);
    say("a handle is there: %x\n", mine.there != 0);
    say("before it: %x\n", mine.before);
    say("behind it: %x\n", mine.behind);
    say("closed: %x\n", NtClose(mine.there) | NtClose(client) | NtClose(port));
    ExitProcess(0);
}
