#include <PalmOS.h>

#include "radar_view.h"

static void FormatTimestamp(Char *timestampP, UInt32 frameTime,
                            Int32 localOffsetSeconds,
                            Boolean localOffsetKnown)
{
    DateTimeType dateTime;
    UInt32 localTime = frameTime;
    UInt32 romVersion = 0;
    Char date[dateStringLength];
    Char time[timeStringLength];
    if (localOffsetKnown) {
        if (localOffsetSeconds >= 0)
            localTime += (UInt32)localOffsetSeconds;
        else
            localTime -= (UInt32)(-localOffsetSeconds);
    } else {
        FtrGet(sysFtrCreator, sysFtrNumROMVersion, &romVersion);
        if (romVersion >= sysMakeROMVersion(4, 0, 0,
            sysROMStageRelease, 0)) {
            Int16 timeZone = (Int16)PrefGetPreference(prefTimeZone);
            Int16 daylight =
                (Int16)PrefGetPreference(prefDaylightSavingAdjustment);
            localTime = TimUTCToTimeZone(frameTime, timeZone, daylight);
        } else {
            UInt32 minutesWest = PrefGetPreference(prefMinutesWestOfGMT);
            if (minutesWest < 24UL * 60UL)
                localTime -= minutesWest * 60UL;
        }
    }
    TimSecondsToDateTime(localTime, &dateTime);
    DateToAscii(dateTime.month, dateTime.day, dateTime.year,
        (DateFormatType)PrefGetPreference(prefDateFormat), date);
    TimeToAscii(dateTime.hour, dateTime.minute,
        (TimeFormatType)PrefGetPreference(prefTimeFormat), time);
    StrPrintF(timestampP, "%s %s", date, time);
}

static void DrawMarker(Coord centerX, Coord centerY)
{
    RectangleType markerBounds;
    IndexedColorType oldColor;
    RGBColorType black;
    black.index = 0;
    black.r = black.g = black.b = 0;
    {
        IndexedColorType index = WinRGBToIndex(&black);
        oldColor = WinSetForeColor(index);
    }
    WinDrawLine(centerX - 5, centerY, centerX - 2, centerY);
    WinDrawLine(centerX + 2, centerY, centerX + 5, centerY);
    WinDrawLine(centerX, centerY - 5, centerX, centerY - 2);
    WinDrawLine(centerX, centerY + 2, centerX, centerY + 5);
    RctSetRectangle(&markerBounds, centerX - 1, centerY - 1, 3, 3);
    WinDrawRectangleFrame(simpleFrame, &markerBounds);
    WinSetForeColor(oldColor);
}

static void RadarImageOrigin(const RectangleType *boundsP,
                             const CanWeatherRadarImage *imageP,
                             Coord *xP, Coord *yP)
{
    Coord imageWidth;
    Coord imageHeight;
    Coord viewportHeight = boundsP->extent.y - 27;
    CanWeatherRadarImageExtent(imageP, &imageWidth, &imageHeight);
    *xP = boundsP->topLeft.x;
    *yP = boundsP->topLeft.y + 14;
    if (imageWidth < boundsP->extent.x)
        *xP += (boundsP->extent.x - imageWidth) / 2;
    if (imageHeight < viewportHeight)
        *yP += (viewportHeight - imageHeight) / 2;
}

void CanWeatherDrawRadar(const RectangleType *boundsP,
                         const Char *cityP, CanWeatherRadarImage *baseMapP,
                         CanWeatherRadarImage *imageP,
                         UInt32 frameTime, Int32 localOffsetSeconds,
                         Boolean localOffsetKnown, Boolean loading)
{
    Coord imageY = boundsP->topLeft.y + 14;
    Coord imageHeight = boundsP->extent.y - 27;
    Coord centerX = boundsP->topLeft.x + boundsP->extent.x / 2;
    Coord centerY = imageY + imageHeight / 2;
    Coord imageX;
    Coord drawnImageY;
    Char timestamp[28];
    WinEraseRectangle(boundsP, 0);
    FntSetFont(boldFont);
    WinDrawTruncChars(cityP != 0 && cityP[0] != '\0' ? cityP : "Radar",
        cityP != 0 ? (Int16)StrLen(cityP) : 5, boundsP->topLeft.x + 2,
        boundsP->topLeft.y + 1, boundsP->extent.x - 4);
    FntSetFont(stdFont);
    if (baseMapP != 0 && (imageP == 0 ||
        CanWeatherRadarImageIsTransparent(imageP))) {
        RadarImageOrigin(boundsP, baseMapP, &imageX, &drawnImageY);
        CanWeatherDrawRadarImage(baseMapP, imageX, drawnImageY);
    }
    if (imageP != 0) {
        RadarImageOrigin(boundsP, imageP, &imageX, &drawnImageY);
        CanWeatherDrawRadarImage(imageP, imageX, drawnImageY);
        DrawMarker(centerX, centerY);
    } else if (!loading) {
        WinDrawChars("Radar unavailable", 17, boundsP->topLeft.x + 18,
                     imageY + 12);
    }
    if (loading) {
        WinDrawChars(imageP != 0 ? "Refreshing..." : "Loading radar...",
            imageP != 0 ? 13 : 16, boundsP->topLeft.x + 4,
            imageY + 2);
    }
    if (frameTime != 0) {
        FormatTimestamp(timestamp, frameTime, localOffsetSeconds,
                        localOffsetKnown);
        FntSetFont(stdFont);
        WinDrawTruncChars(timestamp, StrLen(timestamp),
            boundsP->topLeft.x + 2,
            boundsP->topLeft.y + boundsP->extent.y - 11,
            boundsP->extent.x - 4);
    }
}

Boolean CanWeatherDrawRadarTransition(const RectangleType *boundsP,
    CanWeatherRadarImage *previousP, CanWeatherRadarImage *imageP,
    UInt32 frameTime, Int32 localOffsetSeconds,
    Boolean localOffsetKnown)
{
    Coord imageY = boundsP->topLeft.y + 14;
    Coord imageHeight = boundsP->extent.y - 27;
    Coord centerX = boundsP->topLeft.x + boundsP->extent.x / 2;
    Coord centerY = imageY + imageHeight / 2;
    Coord imageX;
    Coord drawnImageY;
    RectangleType timestampBounds;
    Char timestamp[28];
    RadarImageOrigin(boundsP, imageP, &imageX, &drawnImageY);
    if (!CanWeatherDrawRadarDifference(previousP, imageP,
            imageX, drawnImageY))
        return false;
    DrawMarker(centerX, centerY);
    RctSetRectangle(&timestampBounds, boundsP->topLeft.x,
        boundsP->topLeft.y + boundsP->extent.y - 12,
        boundsP->extent.x, 12);
    WinEraseRectangle(&timestampBounds, 0);
    FormatTimestamp(timestamp, frameTime, localOffsetSeconds,
                    localOffsetKnown);
    FntSetFont(stdFont);
    WinDrawTruncChars(timestamp, StrLen(timestamp),
        boundsP->topLeft.x + 2,
        boundsP->topLeft.y + boundsP->extent.y - 11,
        boundsP->extent.x - 4);
    return true;
}
