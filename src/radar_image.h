#ifndef CANWEATHER_RADAR_IMAGE_H
#define CANWEATHER_RADAR_IMAGE_H

#include <PalmOS.h>

typedef struct CanWeatherRadarImage CanWeatherRadarImage;
typedef struct CanWeatherRadarDecodeJob CanWeatherRadarDecodeJob;

typedef enum CanWeatherRadarDecodeStatus {
    canWeatherRadarDecodeRunning = 0,
    canWeatherRadarDecodeFinished,
    canWeatherRadarDecodeFailed
} CanWeatherRadarDecodeStatus;

CanWeatherRadarImage *CanWeatherDecodeRadarPng(const UInt8 *dataP,
    UInt32 length, UInt16 drawScale);
/* The incremental decoder borrows dataP until it finishes or is cancelled.
   Each Step call performs one setup stage or converts at most rowBudget rows. */
Boolean CanWeatherBeginRadarPngDecode(const UInt8 *dataP, UInt32 length,
    UInt16 drawScale, CanWeatherRadarDecodeJob **jobPP);
UInt16 CanWeatherStepRadarPngDecode(CanWeatherRadarDecodeJob **jobPP,
    UInt16 rowBudget, CanWeatherRadarImage **imagePP);
void CanWeatherCancelRadarPngDecode(CanWeatherRadarDecodeJob **jobPP);
void CanWeatherDeleteRadarImage(CanWeatherRadarImage *imageP);
void CanWeatherConstrainRadarDimensions(Coord *widthP, Coord *heightP);
void CanWeatherRadarImageExtent(const CanWeatherRadarImage *imageP,
                                Coord *widthP, Coord *heightP);
void CanWeatherDrawRadarImage(const CanWeatherRadarImage *imageP,
                              Coord x, Coord y);
CanWeatherRadarImage *CanWeatherCompositeRadarImage(
    CanWeatherRadarImage *imageP, const CanWeatherRadarImage *baseMapP);
Boolean CanWeatherRadarImageIsTransparent(
    const CanWeatherRadarImage *imageP);
Boolean CanWeatherDrawRadarDifference(
    const CanWeatherRadarImage *baseMapP,
    const CanWeatherRadarImage *previousP,
    const CanWeatherRadarImage *imageP, Coord x, Coord y);

#endif
