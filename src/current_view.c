#include <PalmOS.h>

#include "current_view.h"
#include "weather_icons.h"

#define GRAPH_MAX_DAYS 5

typedef struct DailyGraphPoint {
    Char day[4];
    Int16 high;
    Int16 low;
    Boolean hasHigh;
    Boolean hasLow;
} DailyGraphPoint;

static void DrawTextTruncated(const Char *textP, Coord x, Coord y,
                              Coord maximumWidth)
{
    WinDrawTruncChars(textP, (Int16)StrLen(textP), x, y, maximumWidth);
}

static void FormatTenths(Char *targetP, Int16 value)
{
    UInt16 magnitude = value < 0 ? (UInt16)-value : (UInt16)value;
    StrPrintF(targetP, "%s%u.%u", value < 0 ? "-" : "",
              magnitude / 10, magnitude % 10);
}

static const Char *SkipSpaces(const Char *textP)
{
    while (*textP == ' ') textP++;
    return textP;
}

static const Char *DrawWrappedLine(const Char *textP, Coord x, Coord y,
                                   Coord maximumWidth)
{
    UInt16 consumed;
    UInt16 drawn;
    if (textP == 0 || *textP == '\0') return textP;
    consumed = FntWordWrap(textP, maximumWidth);
    if (consumed == 0) consumed = 1;
    drawn = consumed;
    while (drawn > 0 && textP[drawn - 1] == ' ') drawn--;
    WinDrawChars(textP, (Int16)drawn, x, y);
    return SkipSpaces(textP + consumed);
}

static UInt16 WrappedLineCount(const Char *textP, Coord maximumWidth)
{
    UInt16 count = 0;
    while (textP != 0 && *textP != '\0') {
        UInt16 consumed = FntWordWrap(textP, maximumWidth);
        if (consumed == 0) consumed = 1;
        textP = SkipSpaces(textP + consumed);
        count++;
    }
    return count;
}

static void DrawAlertPanel(const Char *alertP, Coord left, Coord top,
                           Coord right, Coord maximumBottom)
{
    RectangleType panel;
    const Char *lineP = alertP;
    Coord lineHeight = FntLineHeight();
    Coord lineY = top + 1;
    Coord width = right - left - 4;
    Coord bottom = top + 2 + WrappedLineCount(alertP, width) * lineHeight;
    if (bottom > maximumBottom) bottom = maximumBottom;
    RctSetRectangle(&panel, left, top, right - left, bottom - top);
    WinDrawRectangleFrame(simpleFrame, &panel);
    while (*lineP != '\0' && lineY + lineHeight <= bottom - 1) {
        lineP = DrawWrappedLine(lineP, left + 2, lineY, width);
        lineY += lineHeight;
    }
}

static UInt16 BuildDailyGraph(const CanWeatherData *weatherP,
                              DailyGraphPoint *pointsP)
{
    UInt16 index;
    UInt16 count = 0;
    MemSet(pointsP, sizeof(DailyGraphPoint) * GRAPH_MAX_DAYS, 0);
    for (index = 0; index < weatherP->forecastCount; index++) {
        const CanWeatherPeriod *periodP = &weatherP->forecasts[index];
        if (periodP->isHigh) {
            UInt16 dayLength;
            if (count >= GRAPH_MAX_DAYS) continue;
            dayLength = StrLen(periodP->name);
            if (dayLength > 3) dayLength = 3;
            MemMove(pointsP[count].day, periodP->name, dayLength);
            pointsP[count].day[dayLength] = '\0';
            pointsP[count].high = periodP->temperature;
            pointsP[count].hasHigh = true;
            count++;
        } else if (count != 0 && !pointsP[count - 1].hasLow) {
            pointsP[count - 1].low = periodP->temperature;
            pointsP[count - 1].hasLow = true;
        }
    }
    return count;
}

static Coord GraphValueY(Int16 value, Int16 minimum, Int16 maximum,
                         Coord plotTop, Coord plotBottom)
{
    Int32 numerator;
    if (maximum <= minimum) return (plotTop + plotBottom) / 2;
    numerator = (Int32)(value - minimum) * (plotBottom - plotTop);
    return plotBottom - (Coord)(numerator / (maximum - minimum));
}

static void SetGraphColor(UInt8 red, UInt8 green, UInt8 blue)
{
    RGBColorType color;
    color.index = 0;
    color.r = red;
    color.g = green;
    color.b = blue;
    {
        IndexedColorType index = WinRGBToIndex(&color);
        WinSetForeColor(index);
    }
}

static Coord DailyGraphTop(const RectangleType *boundsP, Boolean hasAlert)
{
    Coord height = boundsP->extent.y >= 160 ? (hasAlert ? 80 : 90) :
        (hasAlert ? 58 : 56);
    return boundsP->topLeft.y + boundsP->extent.y - height;
}

static void DrawGraphPoint(Coord x, Coord y)
{
    IndexedColorType lineColor = WinSetForeColor(0);
    SetGraphColor(255, 255, 255);
    WinDrawLine(x - 1, y - 2, x + 1, y - 2);
    WinDrawLine(x - 2, y - 1, x + 2, y - 1);
    WinDrawLine(x - 2, y, x + 2, y);
    WinDrawLine(x - 2, y + 1, x + 2, y + 1);
    WinDrawLine(x - 1, y + 2, x + 1, y + 2);
    WinSetForeColor(lineColor);
    WinDrawLine(x - 1, y - 3, x + 1, y - 3);
    WinDrawPixel(x - 2, y - 2);
    WinDrawPixel(x + 2, y - 2);
    WinDrawLine(x - 3, y - 1, x - 3, y + 1);
    WinDrawLine(x + 3, y - 1, x + 3, y + 1);
    WinDrawPixel(x - 2, y + 2);
    WinDrawPixel(x + 2, y + 2);
    WinDrawLine(x - 1, y + 3, x + 1, y + 3);
}

static void DrawDailyGraph(const RectangleType *boundsP,
                           const CanWeatherData *weatherP)
{
    DailyGraphPoint points[GRAPH_MAX_DAYS];
    UInt16 count = BuildDailyGraph(weatherP, points);
    Coord left = boundsP->topLeft.x + 2;
    Coord right = boundsP->topLeft.x + boundsP->extent.x - 3;
    Coord top = DailyGraphTop(boundsP, weatherP->alertCount != 0);
    Coord bottom = boundsP->topLeft.y + boundsP->extent.y - 2;
    Coord plotTop = top + 31;
    Coord plotBottom = bottom - 16;
    Int16 minimum = 32767;
    Int16 maximum = -32768;
    IndexedColorType previousColor;
    FontID previousFont;
    UInt16 index;
    WinDrawGrayLine(left, top, right, top);
    if (count < 2) {
        WinDrawChars("Daily highs and lows unavailable", 31, left + 2,
                     top + 8);
        return;
    }
    for (index = 0; index < count; index++) {
        if (points[index].hasHigh) {
            if (points[index].high < minimum) minimum = points[index].high;
            if (points[index].high > maximum) maximum = points[index].high;
        }
        if (points[index].hasLow) {
            if (points[index].low < minimum) minimum = points[index].low;
            if (points[index].low > maximum) maximum = points[index].low;
        }
    }
    previousFont = FntSetFont(stdFont);
    for (index = 0; index < count; index++) {
        Coord x = left + (Coord)(((UInt32)(2 * index + 1) *
                  (right - left)) / (2 * count));
        Coord textWidth = FntCharsWidth(points[index].day,
            (Int16)StrLen(points[index].day));
        WinDrawChars(points[index].day, (Int16)StrLen(points[index].day),
                     x - textWidth / 2, top + 3);
    }
    previousColor = WinSetForeColor(0);
    SetGraphColor(190, 80, 35);
    for (index = 0; index < count; index++) {
        Coord x = left + (Coord)(((UInt32)(2 * index + 1) *
                  (right - left)) / (2 * count));
        Coord y = GraphValueY(points[index].high, minimum, maximum,
                              plotTop, plotBottom);
        if (index != 0) {
            Coord previousX = left + (Coord)(((UInt32)(2 * index - 1) *
                (right - left)) / (2 * count));
            Coord previousY = GraphValueY(points[index - 1].high, minimum,
                maximum, plotTop, plotBottom);
            WinDrawLine(previousX, previousY, x, y);
        }
    }
    SetGraphColor(25, 85, 175);
    for (index = 0; index < count; index++) {
        Coord x;
        Coord y;
        if (!points[index].hasLow) continue;
        x = left + (Coord)(((UInt32)(2 * index + 1) *
            (right - left)) / (2 * count));
        y = GraphValueY(points[index].low, minimum, maximum,
                        plotTop, plotBottom);
        if (index != 0 && points[index - 1].hasLow) {
            Coord previousX = left + (Coord)(((UInt32)(2 * index - 1) *
                (right - left)) / (2 * count));
            Coord previousY = GraphValueY(points[index - 1].low, minimum,
                maximum, plotTop, plotBottom);
            WinDrawLine(previousX, previousY, x, y);
        }
    }
    SetGraphColor(190, 80, 35);
    for (index = 0; index < count; index++) {
        Coord x = left + (Coord)(((UInt32)(2 * index + 1) *
                  (right - left)) / (2 * count));
        Coord y = GraphValueY(points[index].high, minimum, maximum,
                              plotTop, plotBottom);
        Char value[8];
        Coord textWidth;
        Coord textY;
        DrawGraphPoint(x, y);
        StrPrintF(value, "%d\260", points[index].high);
        textWidth = FntCharsWidth(value, (Int16)StrLen(value));
        textY = y - FntLineHeight() - 5;
        if (textY < top + 3 + FntLineHeight() + 1)
            textY = top + 3 + FntLineHeight() + 1;
        WinDrawChars(value, (Int16)StrLen(value), x - textWidth / 2,
                     textY);
    }
    SetGraphColor(25, 85, 175);
    for (index = 0; index < count; index++) {
        Coord x;
        Coord y;
        Char value[8];
        Coord textWidth;
        if (!points[index].hasLow) continue;
        x = left + (Coord)(((UInt32)(2 * index + 1) *
            (right - left)) / (2 * count));
        y = GraphValueY(points[index].low, minimum, maximum,
                        plotTop, plotBottom);
        DrawGraphPoint(x, y);
        StrPrintF(value, "%d\260", points[index].low);
        textWidth = FntCharsWidth(value, (Int16)StrLen(value));
        WinDrawChars(value, (Int16)StrLen(value), x - textWidth / 2,
                     y + 5);
    }
    WinSetForeColor(previousColor);
    FntSetFont(previousFont);
}

void CanWeatherDrawCurrent(const RectangleType *boundsP,
                           const CanWeatherData *weatherP,
                           Boolean loading)
{
    Char text[64];
    Coord x = boundsP->topLeft.x + 4;
    Coord y = boundsP->topLeft.y + 2;
    Coord right = boundsP->topLeft.x + boundsP->extent.x - 4;
    Coord graphTop = DailyGraphTop(boundsP, weatherP->alertCount != 0);
    Boolean roomy = graphTop >= y + 105;
    Boolean showGraph = true;
    WinEraseRectangle(boundsP, 0);
    if (loading) {
        FntSetFont(boldFont);
        WinDrawChars("Loading Weather Canada...", 25, x + 5, y + 10);
        FntSetFont(stdFont);
        return;
    }
    if (weatherP->forecastCount == 0) {
        WinDrawChars("No weather loaded", 17, x + 15, y + 10);
        return;
    }
    FntSetFont(boldFont);
    DrawTextTruncated(weatherP->city, x, y, boundsP->extent.x - 8);
    CanWeatherDrawIcon(CURRENT_ICON_BASE, weatherP->iconCode,
                       x, y + 15);
    if (weatherP->temperatureTenths % 10 == 0)
        StrPrintF(text, "%d\260C", weatherP->temperatureTenths / 10);
    else
        StrPrintF(text, "%d.%d\260C", weatherP->temperatureTenths / 10,
            weatherP->temperatureTenths < 0
                ? -(weatherP->temperatureTenths % 10)
                : weatherP->temperatureTenths % 10);
    FntSetFont(largeBoldFont);
    WinDrawChars(text, (Int16)StrLen(text), x + 44, y + 20);
    FntSetFont(boldFont);
    DrawTextTruncated(weatherP->condition, x + 44, y + 39,
                      right - (x + 44));
    FntSetFont(stdFont);
    if (weatherP->alertCount == 0 || roomy) {
        StrPrintF(text, "Humidity %d%%", weatherP->humidity);
        WinDrawChars(text, (Int16)StrLen(text), x, y + 58);
        StrPrintF(text, "Wind %s %d km/h", weatherP->windDirection,
                  weatherP->windSpeed);
        DrawTextTruncated(text, x, y + 70, boundsP->extent.x - 8);
    }
    if (roomy) {
        Coord detailY = y + 82;
        Char value[16];
        UInt16 remaining = weatherP->alertCount == 0 ? 2 : 1;
        if (remaining != 0 && weatherP->hasDewPoint) {
            FormatTenths(value, weatherP->dewPointTenths);
            StrPrintF(text, "Dew point %s\260C", value);
            DrawTextTruncated(text, x, detailY, boundsP->extent.x - 8);
            detailY += 12;
            remaining--;
        }
        if (remaining != 0 && weatherP->hasPressure) {
            FormatTenths(value, weatherP->pressureTenths);
            if (weatherP->pressureTendency[0] != '\0')
                StrPrintF(text, "Pressure %s kPa, %s", value,
                          weatherP->pressureTendency);
            else
                StrPrintF(text, "Pressure %s kPa", value);
            DrawTextTruncated(text, x, detailY, boundsP->extent.x - 8);
            detailY += 12;
            remaining--;
        }
        if (remaining != 0 && weatherP->hasWindGust) {
            if (weatherP->hasWindBearing)
                StrPrintF(text, "Gust %d km/h, bearing %d\260",
                          weatherP->windGust, weatherP->windBearing);
            else
                StrPrintF(text, "Wind gust %d km/h",
                          weatherP->windGust);
            DrawTextTruncated(text, x, detailY, boundsP->extent.x - 8);
        } else if (remaining != 0 && weatherP->hasWindBearing) {
            StrPrintF(text, "Wind bearing %d\260", weatherP->windBearing);
            DrawTextTruncated(text, x, detailY, boundsP->extent.x - 8);
        }
    }
    if (weatherP->alertCount != 0 && weatherP->alert[0] != '\0') {
        Coord panelLeft = x;
        Coord panelTop = y + 96;
        UInt16 alertLines;
        FntSetFont(stdFont);
        if (!roomy) {
            /* The 40 px condition icon ends at y + 55. Leave a visible
               compact-layout gap before the alert frame. */
            panelTop = y + 57;
            alertLines = WrappedLineCount(weatherP->alert,
                                          right - panelLeft - 4);
            if (alertLines > 1) {
                showGraph = false;
                graphTop = boundsP->topLeft.y + boundsP->extent.y - 2;
            }
        }
        DrawAlertPanel(weatherP->alert, panelLeft, panelTop, right,
                       graphTop);
        FntSetFont(stdFont);
    }
    if (showGraph) DrawDailyGraph(boundsP, weatherP);
    FntSetFont(stdFont);
}
