// What pntwifi.dll uses of Windows: types, constants and functions, by their documented layouts.
#pragma once
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef int BOOL;
typedef void* HANDLE;
#define IMPORT __declspec(dllimport)
#define EXPORT __declspec(dllexport)
#define INVALID_HANDLE_VALUE ((HANDLE)-1ll)
#define INFINITE 0xFFFFFFFFu
#define SERVICE_STOPPED 1
#define SERVICE_START_PENDING 2
#define SERVICE_STOP_PENDING 3
#define SERVICE_RUNNING 4

typedef struct { u32 a; u16 b, c; u8 d[8]; } GUID;
typedef struct { u64 internal, information, offset; HANDLE hEvent; } OVERLAPPED;
typedef struct { u32 type, state, accepts, error, specific, checkpoint, hint; } SERVICE_STATUS;

// wlanapi.h
typedef struct { u32 source, code; GUID adapter; u32 bytes; void* data; } WlanNews;
typedef struct { GUID id; u16 description[256]; u32 state; } WlanInterface;
typedef struct { u32 count, index; WlanInterface one[1]; } WlanInterfaces;
typedef struct { u32 state, mode; u16 profile[256]; struct { u32 length; u8 ssid[32]; } ssid; } WlanConnection;  // and more
typedef struct { u32 phy, software, hardware; } WlanPhyRadio;  // 1: on, 2: off
typedef struct { u32 count; WlanPhyRadio one[64]; } WlanRadio;
typedef struct { u32 mode; const u16* profile; void *ssid, *addresses; u32 type, flags; } WlanConnectionParameters;
typedef struct { u32 count, index; struct { u16 name[256]; u32 flags; } one[1]; } WlanProfiles;
typedef struct {
    u16 profile[256];
    struct { u32 length; u8 ssid[32]; } ssid;
    u32 type, points, connectable, why, radios, radio[8], more, quality, secured, authentication, cipher, flags, reserved;
} WlanNetwork;
typedef struct { u32 count, index; WlanNetwork one[1]; } WlanNetworks;
IMPORT u32 WlanOpenHandle(u32, void*, u32*, HANDLE*);
IMPORT u32 WlanCloseHandle(HANDLE, void*);
IMPORT u32 WlanEnumInterfaces(HANDLE, void*, WlanInterfaces**);
IMPORT u32 WlanQueryInterface(HANDLE, const GUID*, u32, void*, u32*, void**, u32*);
IMPORT u32 WlanSetInterface(HANDLE, const GUID*, u32, u32, const void*, void*);
IMPORT u32 WlanRegisterNotification(HANDLE, u32, BOOL, void (*)(const WlanNews*, void*), void*, void*, u32*);
IMPORT u32 WlanGetProfileList(HANDLE, const GUID*, void*, WlanProfiles**);
IMPORT u32 WlanSetProfile(HANDLE, const GUID*, u32, const u16*, const u16*, BOOL, void*, u32*);
IMPORT u32 WlanDeleteProfile(HANDLE, const GUID*, const u16*, void*);
IMPORT u32 WlanConnect(HANDLE, const GUID*, const WlanConnectionParameters*, void*);
IMPORT u32 WlanGetAvailableNetworkList(HANDLE, const GUID*, u32, void*, WlanNetworks**);
IMPORT u32 WlanGetProfile(HANDLE, const GUID*, const u16*, void*, u16**, u32*, u32*);
IMPORT BOOL DeviceIoControl(HANDLE, u32, void*, u32, void*, u32, u32*, OVERLAPPED*);
IMPORT void WlanFreeMemory(void*);

IMPORT HANDLE RegisterServiceCtrlHandlerExW(const u16*, u32 (*)(u32, u32, void*, void*), void*);
IMPORT BOOL SetServiceStatus(HANDLE, SERVICE_STATUS*);
IMPORT HANDLE CreateEventW(void*, BOOL, BOOL, const u16*);
IMPORT BOOL SetEvent(HANDLE);
IMPORT HANDLE CreateThread(void*, u64, u32 (*)(void*), void*, u32, u32*);
IMPORT u32 WaitForMultipleObjects(u32, const HANDLE*, BOOL, u32);
IMPORT HANDLE CreateFileW(const u16*, u32, u32, void*, u32, u32, HANDLE);
IMPORT BOOL ReadFile(HANDLE, void*, u32, u32*, OVERLAPPED*);
IMPORT BOOL CancelIoEx(HANDLE, OVERLAPPED*);
IMPORT BOOL CloseHandle(HANDLE);
IMPORT int MultiByteToWideChar(u32, u32, const void*, int, u16*, int);
