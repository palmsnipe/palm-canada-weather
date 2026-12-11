#ifndef CANWEATHER_RADAR_VIEW_H
#define CANWEATHER_RADAR_VIEW_H

#include <PalmOS.h>
#include "radar_image.h"

Coord CanWeatherRadarMapHeight(const RectangleType *boundsP,
                              const Char *cityP);
void CanWeatherDrawRadar(const RectangleType *boundsP,
                         const Char *cityP, CanWeatherRadarImage *baseMapP,
                         CanWeatherRadarImage *imageP,
                         UInt32 frameTime, Int32 localOffsetSeconds,
                         Boolean localOffsetKnown, Boolean loading);
Boolean CanWeatherDrawRadarTransition(const RectangleType *boundsP,
    const Char *cityP, const CanWeatherRadarImage *baseMapP,
    const CanWeatherRadarImage *previousP, const CanWeatherRadarImage *imageP,
    UInt32 frameTime, Int32 localOffsetSeconds,
    Boolean localOffsetKnown);

#endif
