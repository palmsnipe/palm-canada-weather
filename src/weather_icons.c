#include <PalmOS.h>

#include "weather_icons.h"

#define CURRENT_ICON_HD_BASE 5000

static UInt16 DisplayDensity(void)
{
    UInt32 romVersion = 0;
    UInt32 density = kDensityLow;
    if (FtrGet(sysFtrCreator, sysFtrNumROMVersion, &romVersion) != errNone ||
        romVersion < sysMakeROMVersion(5, 0, 0, sysROMStageRelease, 0))
        return kDensityLow;
    if (WinScreenGetAttribute(winScreenDensity, &density) == errNone &&
        density >= kDensityLow)
        return (UInt16)density;
    return kDensityLow;
}

void CanWeatherDrawIcon(UInt16 base, UInt16 code, Coord x, Coord y)
{
    Boolean nativeCoordinates = DisplayDensity() >= kDensityDouble;
    UInt16 resourceBase = base;
    MemHandle iconH;
    const UInt8 *dataP;
    UInt32 dataLength;
    UInt16 width;
    UInt16 height;
    UInt16 paletteCount;
    UInt16 row;
    UInt16 column;
    UInt32 pixelCount;
    UInt32 packedLength;
    const UInt8 *paletteP;
    const UInt8 *pixelsP;
    UInt16 previousValue = 0xffff;
    UInt16 previousCoordinates = kCoordinatesStandard;
    IndexedColorType previousColor;
    if (nativeCoordinates) {
        resourceBase = base == CURRENT_ICON_BASE ? CURRENT_ICON_HD_BASE :
            CURRENT_ICON_BASE;
    }
    iconH = DmGetResource('wico', resourceBase + code);
    if (iconH == 0 && nativeCoordinates) {
        nativeCoordinates = false;
        iconH = DmGetResource('wico', base + code);
    }
    if (iconH == 0) {
        WinDrawChars("[?]", 3, x, y);
        return;
    }
    dataP = (const UInt8 *)MemHandleLock(iconH);
    dataLength = MemHandleSize(iconH);
    if (dataP == 0 || dataLength < 3) {
        if (dataP != 0) MemHandleUnlock(iconH);
        DmReleaseResource(iconH);
        WinDrawChars("[?]", 3, x, y);
        return;
    }
    width = dataP[0];
    height = dataP[1];
    paletteCount = dataP[2];
    pixelCount = (UInt32)width * height;
    packedLength = (pixelCount * 6UL + 7UL) / 8UL;
    if (width == 0 || height == 0 || paletteCount == 0 ||
        paletteCount > 63 ||
        dataLength != 3UL + (UInt32)paletteCount * 2UL + packedLength) {
        MemHandleUnlock(iconH);
        DmReleaseResource(iconH);
        WinDrawChars("[?]", 3, x, y);
        return;
    }
    paletteP = dataP + 3;
    pixelsP = paletteP + paletteCount * 2;
    if (nativeCoordinates) {
        previousCoordinates = WinSetCoordinateSystem(kCoordinatesNative);
        x *= 2;
        y *= 2;
    }
    previousColor = WinSetForeColor(0);
    for (row = 0; row < height; row++) {
        column = 0;
        while (column < width) {
            UInt32 pixelIndex = (UInt32)row * width + column;
            UInt32 bitOffset = pixelIndex * 6UL;
            UInt32 byteOffset = bitOffset >> 3;
            UInt16 packed = (UInt16)pixelsP[byteOffset] << 8;
            UInt16 paletteIndex;
            UInt16 value;
            UInt16 runEnd;
            if (byteOffset + 1 < packedLength)
                packed |= pixelsP[byteOffset + 1];
            paletteIndex = (packed >> (10 - (bitOffset & 7))) & 0x3f;
            if (paletteIndex >= paletteCount) {
                column++;
                continue;
            }
            runEnd = column + 1;
            while (runEnd < width) {
                UInt32 nextIndex = (UInt32)row * width + runEnd;
                UInt32 nextBit = nextIndex * 6UL;
                UInt32 nextByte = nextBit >> 3;
                UInt16 nextPacked = (UInt16)pixelsP[nextByte] << 8;
                UInt16 nextPaletteIndex;
                if (nextByte + 1 < packedLength)
                    nextPacked |= pixelsP[nextByte + 1];
                nextPaletteIndex =
                    (nextPacked >> (10 - (nextBit & 7))) & 0x3f;
                if (nextPaletteIndex != paletteIndex) break;
                runEnd++;
            }
            value = ((UInt16)paletteP[paletteIndex * 2] << 8) |
                paletteP[paletteIndex * 2 + 1];
            if (value != previousValue) {
                RGBColorType color;
                UInt16 red = (value >> 11) & 0x1f;
                UInt16 green = (value >> 5) & 0x3f;
                UInt16 blue = value & 0x1f;
                color.index = 0;
                color.r = (UInt8)((red << 3) | (red >> 2));
                color.g = (UInt8)((green << 2) | (green >> 4));
                color.b = (UInt8)((blue << 3) | (blue >> 2));
                {
                    IndexedColorType index = WinRGBToIndex(&color);
                    WinSetForeColor(index);
                }
                previousValue = value;
            }
            if (runEnd == column + 1)
                WinDrawPixel(x + column, y + row);
            else
                WinDrawLine(x + column, y + row, x + runEnd - 1, y + row);
            column = runEnd;
        }
    }
    WinSetForeColor(previousColor);
    if (nativeCoordinates) WinSetCoordinateSystem(previousCoordinates);
    MemHandleUnlock(iconH);
    DmReleaseResource(iconH);
}
