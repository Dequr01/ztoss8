// ARM32: the last answers of a server that closes its port. wow64.dll hands them over in a structure of its own, with the
// message as it is. It refuses an unknown class itself, with its own status.
// link: ntdll.dll kernelbase.dll
#include "arm32.h"
#define CALLBACK
#define THREAD
typedef u32 Size;
typedef struct { u16 length, size; const u16* text; } Bytes;
typedef struct { u32 length; HANDLE root; Bytes* name; u32 attributes; void *sd, *qos; } Object;
typedef struct { u16 data, total, type, view; u32 pid, tid, id, callback; u32 word; } Message;
enum { ROUNDS = 500, CLIENTS = 4, SENT = 0x10000, REQUEST = 0x20000, MARKED = 0x40000 };

IMPORT i32 NtAlpcCreatePort(HANDLE*, Object*, void*);
IMPORT i32 NtAlpcConnectPort(HANDLE*, Bytes*, Object*, void*, u32, void*, void*, Size*, void*, void*, i64*);
IMPORT i32 NtAlpcAcceptConnectPort(HANDLE*, HANDLE, u32, void*, void*, void*, Message*, void*, u32);
IMPORT i32 NtAlpcSendWaitReceivePort(HANDLE, u32, Message*, void*, Message*, Size*, void*, i64*);
IMPORT i32 NtAlpcQueryInformation(HANDLE, u32, void*, u32, u32*);
IMPORT i32 NtClose(HANDLE);
IMPORT i32 TpAllocAlpcCompletionEx(void**, HANDLE, void (*)(void*, void*, void*, void*), void*, void*);
IMPORT i32 TpCallbackSendAlpcMessageOnCompletion(void*, HANDLE, u32, Message*);
IMPORT void TpWaitForAlpcCompletion(void*);
IMPORT void TpReleaseAlpcCompletion(void*);
IMPORT HANDLE CreateThread(void*, u32, u32 (*)(void*), void*, u32, u32*);
IMPORT u32 WaitForSingleObject(HANDLE, u32);
IMPORT HANDLE CreateEventW(void*, i32, i32, const u16*);
IMPORT i32 SetEvent(HANDLE);
IMPORT void Sleep(u32);
IMPORT const u16* GetCommandLineW(void);
#include "../src/promise.h"
