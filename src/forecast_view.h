#ifndef CANWEATHER_FORECAST_VIEW_H
#define CANWEATHER_FORECAST_VIEW_H

#include <PalmOS.h>

#include "canweather_parser.h"

const CanWeatherPeriod *CanWeatherForecastAtPoint(const CanWeatherData *weatherP,
    UInt16 offset, Coord x, Coord y);

void CanWeatherUpdateForecastScrollBar(const CanWeatherData *weatherP,
                                       UInt16 *offsetP);
void CanWeatherDrawForecast(const RectangleType *boundsP,
                            const CanWeatherData *weatherP,
                            UInt16 offset);
void CanWeatherScrollForecastTo(const CanWeatherData *weatherP,
                                UInt16 *offsetP, Int16 requestedOffset);

#endif
