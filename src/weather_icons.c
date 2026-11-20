#include <PalmOS.h>

#include "weather_icons.h"

void CanWeatherDrawIcon(UInt16 base, UInt16 code, Coord x, Coord y)
{
    MemHandle iconH = DmGetResource(bitmapRsc, base + code);
    BitmapType *bitmapP = iconH != 0 ? MemHandleLock(iconH) : 0;
    if (bitmapP != 0) {
        WinDrawBitmap(bitmapP, x, y);
        MemHandleUnlock(iconH);
    } else {
        WinDrawChars("[?]", 3, x, y);
    }
    if (iconH != 0) DmReleaseResource(iconH);
}
