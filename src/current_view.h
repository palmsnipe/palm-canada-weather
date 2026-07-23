#ifndef CANWEATHER_CURRENT_VIEW_H
#define CANWEATHER_CURRENT_VIEW_H

#include <PalmOS.h>

#include "canweather_parser.h"

void CanWeatherDrawCurrent(const RectangleType *boundsP,
                           const CanWeatherData *weatherP,
                           Boolean loading);

#endif
