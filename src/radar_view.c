#include <PalmOS.h>

#include "radar_view.h"

#define RADAR_TITLE_HEIGHT 14
#define RADAR_FOOTER_HEIGHT 13

static Coord RadarTitleHeight(const Char *cityP, Coord width)
{
    FontID previousFont;
    Coord height = RADAR_TITLE_HEIGHT;
    if (cityP == 0 || *cityP == '\0') return height;
    previousFont = FntSetFont(boldFont);
    if (FntCharsWidth(cityP, (Int16)StrLen(cityP)) > width - 4)
        height += FntLineHeight();
    FntSetFont(previousFont);
    return height;
}

Coord CanWeatherRadarMapHeight(const RectangleType *boundsP,
                              const Char *cityP)
{
    return boundsP->extent.y - RADAR_FOOTER_HEIGHT -
        RadarTitleHeight(cityP, boundsP->extent.x);
}

static void FormatTimestamp(Char *timestampP, UInt32 frameTime,
                            Int32 localOffsetSeconds,
                            Boolean localOffsetKnown)
{
    DateTimeType dateTime;
    UInt32 localTime = frameTime;
    UInt32 romVersion = 0;
    Char date[dowLongDateStrLength];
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

static void DrawRadarFooter(const RectangleType *boundsP, UInt32 frameTime,
    Int32 localOffsetSeconds, Boolean localOffsetKnown, const Char *statusP)
{
    Char timestamp[dowLongDateStrLength + timeStringLength];
    if (statusP == 0) {
        if (frameTime == 0) return;
        FormatTimestamp(timestamp, frameTime, localOffsetSeconds,
                        localOffsetKnown);
        statusP = timestamp;
    }
    FntSetFont(stdFont);
    WinDrawTruncChars(statusP, (Int16)StrLen(statusP),
        boundsP->topLeft.x + 2,
        boundsP->topLeft.y + boundsP->extent.y - FntLineHeight(),
        boundsP->extent.x - 4);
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

static void RadarImageOrigin(const RectangleType *boundsP, Coord titleHeight,
                             const CanWeatherRadarImage *imageP,
                             Coord *xP, Coord *yP)
{
    Coord imageWidth;
    Coord imageHeight;
    Coord viewportHeight = boundsP->extent.y - titleHeight - RADAR_FOOTER_HEIGHT;
    CanWeatherRadarImageExtent(imageP, &imageWidth, &imageHeight);
    *xP = boundsP->topLeft.x;
    *yP = boundsP->topLeft.y + titleHeight;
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
    Coord titleHeight = RadarTitleHeight(cityP, boundsP->extent.x);
    Coord imageY = boundsP->topLeft.y + titleHeight;
    Coord imageHeight = boundsP->extent.y - titleHeight - RADAR_FOOTER_HEIGHT;
    Coord centerX = boundsP->topLeft.x + boundsP->extent.x / 2;
    Coord centerY = imageY + imageHeight / 2;
    Coord imageX;
    Coord drawnImageY;
    Coord titleX = boundsP->topLeft.x + 2;
    Coord titleY = boundsP->topLeft.y + 1;
    Coord titleWidth = boundsP->extent.x - 4;
    WinEraseRectangle(boundsP, 0);
    FntSetFont(boldFont);
    if (cityP == 0 || *cityP == '\0') cityP = "Radar";
    if (titleHeight > RADAR_TITLE_HEIGHT) {
        UInt16 length = FntWordWrap(cityP, titleWidth);
        WinDrawTruncChars(cityP, length, titleX, titleY, titleWidth);
        cityP += length;
        while (*cityP == ' ') cityP++;
        titleY += FntLineHeight();
    }
    WinDrawTruncChars(cityP, (Int16)StrLen(cityP), titleX, titleY, titleWidth);
    FntSetFont(stdFont);
    if (baseMapP != 0 && (imageP == 0 ||
        CanWeatherRadarImageIsTransparent(imageP))) {
        RadarImageOrigin(boundsP, titleHeight, baseMapP, &imageX, &drawnImageY);
        CanWeatherDrawRadarImage(baseMapP, imageX, drawnImageY);
    }
    if (imageP != 0) {
        RadarImageOrigin(boundsP, titleHeight, imageP, &imageX, &drawnImageY);
        CanWeatherDrawRadarImage(imageP, imageX, drawnImageY);
        DrawMarker(centerX, centerY);
    } else if (!loading) {
        WinDrawChars("Radar unavailable", 17, boundsP->topLeft.x + 18,
                     imageY + 12);
    }
    DrawRadarFooter(boundsP, frameTime, localOffsetSeconds, localOffsetKnown,
        loading ? (imageP != 0 ? "Refreshing radar..." : "Loading radar...") : 0);
}

Boolean CanWeatherDrawRadarTransition(const RectangleType *boundsP,
    const Char *cityP, const CanWeatherRadarImage *baseMapP,
    const CanWeatherRadarImage *previousP, const CanWeatherRadarImage *imageP,
    UInt32 frameTime, Int32 localOffsetSeconds,
    Boolean localOffsetKnown)
{
    Coord titleHeight = RadarTitleHeight(cityP, boundsP->extent.x);
    Coord imageY = boundsP->topLeft.y + titleHeight;
    Coord imageHeight = boundsP->extent.y - titleHeight - RADAR_FOOTER_HEIGHT;
    Coord centerX = boundsP->topLeft.x + boundsP->extent.x / 2;
    Coord centerY = imageY + imageHeight / 2;
    Coord imageX;
    Coord drawnImageY;
    RectangleType timestampBounds;
    RadarImageOrigin(boundsP, titleHeight, imageP, &imageX, &drawnImageY);
    if (baseMapP != 0 && CanWeatherRadarImageIsTransparent(imageP)) {
        Coord baseX, baseY;
        RadarImageOrigin(boundsP, titleHeight, baseMapP, &baseX, &baseY);
        if (baseX != imageX || baseY != drawnImageY) return false;
    }
    if (!CanWeatherDrawRadarDifference(baseMapP, previousP, imageP,
            imageX, drawnImageY))
        return false;
    DrawMarker(centerX, centerY);
    FntSetFont(stdFont);
    RctSetRectangle(&timestampBounds, boundsP->topLeft.x,
        boundsP->topLeft.y + boundsP->extent.y - FntLineHeight(),
        boundsP->extent.x, FntLineHeight());
    WinEraseRectangle(&timestampBounds, 0);
    DrawRadarFooter(boundsP, frameTime, localOffsetSeconds, localOffsetKnown, 0);
    return true;
}
