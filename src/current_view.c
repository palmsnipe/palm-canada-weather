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
        if (lineY + 2 * lineHeight > bottom - 1) {
            DrawTextTruncated(lineP, left + 2, lineY, width);
            break;
        }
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
    numerator = ((Int32)value - minimum) * (plotBottom - plotTop);
    return plotBottom - (Coord)(numerator / ((Int32)maximum - minimum));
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

static void DrawCenteredGraphText(const Char *textP, Coord center, Coord y,
                                  Coord columnWidth)
{
    Int16 length = (Int16)StrLen(textP);
    Coord width = FntCharsWidth(textP, length);
    if (width > columnWidth) width = columnWidth;
    WinDrawTruncChars(textP, length, center - width / 2, y, width);
}

static void DrawDailyGraph(const RectangleType *boundsP,
                           const CanWeatherData *weatherP)
{
    DailyGraphPoint points[GRAPH_MAX_DAYS];
    Coord centers[GRAPH_MAX_DAYS];
    Coord highs[GRAPH_MAX_DAYS];
    Coord lows[GRAPH_MAX_DAYS];
    UInt16 count = BuildDailyGraph(weatherP, points);
    Coord left = boundsP->topLeft.x + 2;
    Coord right = boundsP->topLeft.x + boundsP->extent.x - 3;
    Coord top = DailyGraphTop(boundsP, weatherP->alertCount != 0);
    Coord bottom = boundsP->topLeft.y + boundsP->extent.y - 2;
    Coord lineHeight = FntLineHeight();
    Coord highLabelY = top + 3 + lineHeight;
    Coord lowLabelY = bottom - lineHeight;
    Coord plotTop = highLabelY + lineHeight + 4;
    Coord plotBottom = lowLabelY - 4;
    Coord columnWidth;
    Int16 minimum = 32767;
    Int16 maximum = -32768;
    IndexedColorType previousColor;
    UInt16 index;

    WinDrawGrayLine(left, top, right, top);
    if (count < 2) {
        const Char *messageP = "Daily highs and lows unavailable";
        DrawTextTruncated(messageP, left + 2, top + 8, right - left - 2);
        return;
    }
    columnWidth = (right - left) / count - 2;
    for (index = 0; index < count; index++) {
        const DailyGraphPoint *pointP = &points[index];
        if (pointP->high < minimum) minimum = pointP->high;
        if (pointP->high > maximum) maximum = pointP->high;
        if (pointP->hasLow) {
            if (pointP->low < minimum) minimum = pointP->low;
            if (pointP->low > maximum) maximum = pointP->low;
        }
    }
    for (index = 0; index < count; index++) {
        centers[index] = left + (Coord)(((UInt32)(2 * index + 1) *
            (right - left)) / (2 * count));
        highs[index] = GraphValueY(points[index].high, minimum, maximum,
                                  plotTop, plotBottom);
        if (points[index].hasLow)
            lows[index] = GraphValueY(points[index].low, minimum, maximum,
                                     plotTop, plotBottom);
        DrawCenteredGraphText(points[index].day, centers[index], top + 3,
                              columnWidth);
    }
    previousColor = WinSetForeColor(0);
    SetGraphColor(190, 80, 35);
    for (index = 1; index < count; index++)
        WinDrawLine(centers[index - 1], highs[index - 1],
                    centers[index], highs[index]);
    for (index = 0; index < count; index++) {
        Char value[8];
        DrawGraphPoint(centers[index], highs[index]);
        StrPrintF(value, "%d\260", points[index].high);
        DrawCenteredGraphText(value, centers[index], highLabelY, columnWidth);
    }
    SetGraphColor(25, 85, 175);
    for (index = 1; index < count; index++) {
        if (points[index - 1].hasLow && points[index].hasLow)
            WinDrawLine(centers[index - 1], lows[index - 1],
                        centers[index], lows[index]);
    }
    for (index = 0; index < count; index++) {
        Char value[8];
        if (!points[index].hasLow) continue;
        DrawGraphPoint(centers[index], lows[index]);
        StrPrintF(value, "%d\260", points[index].low);
        DrawCenteredGraphText(value, centers[index], lowLabelY, columnWidth);
    }
    WinSetForeColor(previousColor);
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
    Boolean roomy;
    Boolean wrappedCity;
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
    wrappedCity = FntCharsWidth(weatherP->city, StrLen(weatherP->city)) >
        right - x;
    if (wrappedCity) {
        const Char *restP = DrawWrappedLine(weatherP->city, x, y, right - x);
        y += FntLineHeight();
        DrawTextTruncated(restP, x, y, right - x);
    } else {
        WinDrawChars(weatherP->city, (Int16)StrLen(weatherP->city), x, y);
    }
    roomy = graphTop >= y + 105;
    CanWeatherDrawIcon(CURRENT_ICON_BASE, weatherP->iconCode,
                       x, y + 15);
    if (weatherP->temperatureTenths % 10 == 0)
        StrPrintF(text, "%d\260C", weatherP->temperatureTenths / 10);
    else {
        Char value[16];
        FormatTenths(value, weatherP->temperatureTenths);
        StrPrintF(text, "%s\260C", value);
    }
    FntSetFont(largeBoldFont);
    WinDrawChars(text, (Int16)StrLen(text), x + 44, y + 20);
    FntSetFont(boldFont);
    {
        Coord conditionX = x + 44;
        Coord conditionWidth = right - conditionX;
        const Char *restP = DrawWrappedLine(weatherP->condition,
            conditionX, y + 36, conditionWidth);
        if (*restP != '\0')
            DrawTextTruncated(restP, conditionX, y + 36 + FntLineHeight(),
                              conditionWidth);
    }
    FntSetFont(stdFont);
    if (wrappedCity && !roomy && weatherP->alertCount == 0) {
        StrPrintF(text, "%d%% humidity   %s %d km/h", weatherP->humidity,
                  weatherP->windDirection, weatherP->windSpeed);
        DrawTextTruncated(text, x, y + 58, right - x);
    } else if (weatherP->alertCount == 0 || roomy) {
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
            /* Keep the warning clear of both lines of conditions text. */
            panelTop = y + 62;
            alertLines = WrappedLineCount(weatherP->alert,
                                          right - panelLeft - 4);
            if (panelTop + 3 + alertLines * FntLineHeight() > graphTop) {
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
