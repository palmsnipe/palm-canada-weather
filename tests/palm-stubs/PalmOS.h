#ifndef TEST_PALM_OS_H
#define TEST_PALM_OS_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t UInt8;
typedef uint16_t UInt16;
typedef uint32_t UInt32;
typedef int16_t Int16;
typedef int32_t Int32;
typedef int16_t Coord;
typedef bool Boolean;
typedef char Char;
typedef UInt16 Err;
typedef struct TestHandle *MemHandle;
#define errNone 0
typedef UInt8 IndexedColorType;
typedef struct RGBColorType {
    UInt8 index, r, g, b;
} RGBColorType;

#define MemSet(p, size, value) memset(p, value, size)
#define MemMove memmove
#define MemCmp memcmp

void *MemPtrNew(UInt32 size);
void MemPtrFree(void *p);
MemHandle MemHandleNew(UInt32 size);
UInt32 MemHandleSize(MemHandle h);
Err MemHandleResize(MemHandle h, UInt32 size);
void *MemHandleLock(MemHandle h);
Err MemHandleUnlock(MemHandle h);
Err MemHandleFree(MemHandle h);
IndexedColorType WinRGBToIndex(const RGBColorType *colorP);
IndexedColorType WinSetForeColor(IndexedColorType color);
void WinDrawPixel(Coord x, Coord y);
void WinDrawLine(Coord x0, Coord y0, Coord x1, Coord y1);

#endif
