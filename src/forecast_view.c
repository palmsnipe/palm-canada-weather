#include <PalmOS.h>

#include "forecast_view.h"
#include "resource.h"
#include "weather_icons.h"

#define FORECAST_MIN_ROW_HEIGHT 35

static void DrawTextTruncated(const Char *textP, Coord x, Coord y,
                              Coord maximumWidth)
{
    WinDrawTruncChars(textP, (Int16)StrLen(textP), x, y, maximumWidth);
}

static const Char *SkipSpaces(const Char *textP)
{
    while (*textP == ' ') textP++;
    return textP;
}

static void DrawSummary(const Char *textP, Coord x, Coord y,
                        Coord maximumWidth)
{
    UInt16 consumed;
    UInt16 drawn;
    Coord lineHeight = FntLineHeight();
    const Char *secondLineP;
    if (textP == 0 || textP[0] == '\0') return;
    consumed = FntWordWrap(textP, maximumWidth);
    if (consumed == 0) consumed = 1;
    drawn = consumed;
    while (drawn > 0 && textP[drawn - 1] == ' ') drawn--;
    WinDrawChars(textP, (Int16)drawn, x, y);
    secondLineP = SkipSpaces(textP + consumed);
    if (*secondLineP != '\0')
        DrawTextTruncated(secondLineP, x, y + lineHeight, maximumWidth);
}

static UInt16 ForecastRowsForBounds(const RectangleType *boundsP)
{
    UInt16 visible = boundsP->extent.y / FORECAST_MIN_ROW_HEIGHT;
    return visible == 0 ? 1 : visible;
}

static UInt16 ForecastVisibleRows(void)
{
    FormType *formP = FrmGetActiveForm();
    UInt16 gadgetIndex = FrmGetObjectIndex(formP, ForecastGadget);
    RectangleType bounds;
    FrmGetObjectBounds(formP, gadgetIndex, &bounds);
    return ForecastRowsForBounds(&bounds);
}

void CanWeatherUpdateForecastScrollBar(const CanWeatherData *weatherP,
                                       UInt16 *offsetP)
{
    FormType *formP;
    ScrollBarType *barP;
    UInt16 visible;
    UInt16 maximum;
    UInt16 barIndex;
    formP = FrmGetActiveForm();
    visible = ForecastVisibleRows();
    maximum = weatherP->forecastCount > visible
        ? weatherP->forecastCount - visible : 0;
    if (*offsetP > maximum) *offsetP = maximum;
    barIndex = FrmGetObjectIndex(formP, ForecastScrollBar);
    barP = (ScrollBarType *)FrmGetObjectPtr(formP, barIndex);
    SclSetScrollBar(barP, *offsetP, 0, maximum, visible);
}

static void DrawForecastRow(const RectangleType *boundsP,
                            const CanWeatherData *weatherP,
                            UInt16 offset, UInt16 row)
{
    UInt16 visible = ForecastRowsForBounds(boundsP);
    UInt16 index = offset + row;
    Coord rowHeight = boundsP->extent.y / visible;
    Coord y = boundsP->topLeft.y + row * rowHeight;
    Coord contentOffset = 1 + (rowHeight - FORECAST_MIN_ROW_HEIGHT) / 2;
    Coord textX = boundsP->topLeft.x + 23;
    Coord textRight = boundsP->topLeft.x + boundsP->extent.x - 6;
    RectangleType rowBounds;
    const CanWeatherPeriod *periodP;
    Char temperature[16];
    Coord temperatureX;
    Int16 temperatureLength;
    Coord titleHeight;
    RctSetRectangle(&rowBounds, boundsP->topLeft.x, y,
                    boundsP->extent.x, rowHeight);
    WinEraseRectangle(&rowBounds, 0);
    if (index >= weatherP->forecastCount) return;
    periodP = &weatherP->forecasts[index];
    CanWeatherDrawIcon(FORECAST_ICON_BASE, periodP->iconCode,
                       boundsP->topLeft.x + 1,
                       y + contentOffset + 7);
    FntSetFont(index == 0 ? boldFont : stdFont);
    StrPrintF(temperature, "%s %d\260", periodP->isHigh ? "H" : "L",
              periodP->temperature);
    temperatureLength = (Int16)StrLen(temperature);
    temperatureX = textRight - FntCharsWidth(temperature, temperatureLength);
    titleHeight = FntLineHeight();
    DrawTextTruncated(periodP->name, textX, y + contentOffset,
                      temperatureX - textX - 3);
    WinDrawChars(temperature, temperatureLength, temperatureX,
                 y + contentOffset);
    FntSetFont(stdFont);
    DrawSummary(periodP->summary, textX, y + contentOffset + titleHeight,
                textRight - textX);
    WinDrawGrayLine(boundsP->topLeft.x, y + rowHeight - 1,
        boundsP->topLeft.x + boundsP->extent.x - 1,
        y + rowHeight - 1);
    FntSetFont(stdFont);
}

const CanWeatherPeriod *CanWeatherForecastAtPoint(const CanWeatherData *weatherP,
    UInt16 offset, Coord x, Coord y)
{
    FormType *formP = FrmGetActiveForm();
    RectangleType bounds;
    UInt16 visible;
    UInt16 row;
    FrmGetObjectBounds(formP, FrmGetObjectIndex(formP, ForecastGadget),
                       &bounds);
    if (!RctPtInRectangle(x, y, &bounds)) return 0;
    visible = ForecastRowsForBounds(&bounds);
    row = (y - bounds.topLeft.y) / (bounds.extent.y / visible);
    if (row >= visible || offset + row >= weatherP->forecastCount) return 0;
    return &weatherP->forecasts[offset + row];
}

void CanWeatherDrawForecast(const RectangleType *boundsP,
                            const CanWeatherData *weatherP,
                            UInt16 offset)
{
    UInt16 row;
    UInt16 visible = ForecastRowsForBounds(boundsP);
    WinEraseRectangle(boundsP, 0);
    if (weatherP->forecastCount == 0) {
        WinDrawChars("No forecast loaded", 18, boundsP->topLeft.x + 12,
                     boundsP->topLeft.y + 10);
        return;
    }
    for (row = 0; row < visible; row++)
        DrawForecastRow(boundsP, weatherP, offset, row);
}

void CanWeatherScrollForecastTo(const CanWeatherData *weatherP,
                                UInt16 *offsetP, Int16 requestedOffset)
{
    FormType *formP = FrmGetActiveForm();
    UInt16 gadgetIndex = FrmGetObjectIndex(formP, ForecastGadget);
    RectangleType bounds;
    RectangleType scrollBounds;
    RectangleType vacatedBounds;
    UInt16 oldOffset = *offsetP;
    UInt16 visible;
    UInt16 maximum;
    Coord rowHeight;
    FrmGetObjectBounds(formP, gadgetIndex, &bounds);
    visible = ForecastRowsForBounds(&bounds);
    maximum = weatherP->forecastCount > visible
        ? weatherP->forecastCount - visible : 0;
    if (requestedOffset < 0) requestedOffset = 0;
    if ((UInt16)requestedOffset > maximum) requestedOffset = maximum;
    *offsetP = (UInt16)requestedOffset;
    CanWeatherUpdateForecastScrollBar(weatherP, offsetP);
    if (*offsetP == oldOffset) return;
    rowHeight = bounds.extent.y / visible;
    RctSetRectangle(&scrollBounds, bounds.topLeft.x, bounds.topLeft.y,
                    bounds.extent.x, rowHeight * visible);
    if (*offsetP == oldOffset + 1) {
        WinScrollRectangle(&scrollBounds, winUp, rowHeight, &vacatedBounds);
        DrawForecastRow(&bounds, weatherP, *offsetP, visible - 1);
    } else if (oldOffset == *offsetP + 1) {
        WinScrollRectangle(&scrollBounds, winDown, rowHeight,
                           &vacatedBounds);
        DrawForecastRow(&bounds, weatherP, *offsetP, 0);
    } else {
        CanWeatherDrawForecast(&bounds, weatherP, *offsetP);
    }
}
