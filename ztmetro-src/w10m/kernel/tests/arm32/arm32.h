// What the tests in 32-bit code share.
#pragma once
#include "../src/test.h"
typedef struct { u32 flags, r[13], sp, lr, pc, cpsr, fpscr, pad; u64 d[32]; u32 debug[20]; } Registers;  // CONTEXT
_Static_assert(sizeof(Registers) == 0x1A0, "CONTEXT of ARM");
typedef struct { u32 code, flags; void* next; u32 address, count, info[15]; } Record;
typedef struct { Record* record; Registers* registers; } Pointers;

IMPORT void* VirtualAlloc(void*, u32, u32, u32);
IMPORT int VirtualFree(void*, u32, u32);
IMPORT int VirtualProtect(void*, u32, u32, u32*);
IMPORT int FlushInstructionCache(HANDLE, const void*, u32);
