#ifndef CANWEATHER_STATE_H
#define CANWEATHER_STATE_H

#include <PalmOS.h>

#include "canweather_http.h"
#include "canweather_parser.h"
#include "radar_image.h"

#define CITY_MAX_RESULTS 20
#define RADAR_FRAME_COUNT 11

typedef enum CanWeatherView {
    canWeatherViewCurrent = 0,
    canWeatherViewForecast,
    canWeatherViewRadar,
    canWeatherViewCity
} CanWeatherView;

typedef enum CanWeatherRequestKind {
    canWeatherRequestWeather = 0,
    canWeatherRequestRadar,
    canWeatherRequestBaseMap
} CanWeatherRequestKind;

typedef struct AppState {
    UInt16 tlsRefNum;
    Boolean tlsLoaded;
    Boolean tlsOpen;
    UInt16 tlsProtocol;
    UInt16 forecastOffset;
    const CanWeatherPeriod *forecastPressedP;
    Char cityId[12];
    Char cityResultIds[CITY_MAX_RESULTS][12];
    Char cityResultLabels[CITY_MAX_RESULTS][48];
    Char *cityResultChoices[CITY_MAX_RESULTS];
    UInt16 cityResultCount;
    Boolean loading;
    Boolean fetchPending;
    Boolean weatherFetchEventQueued;
    Boolean radarFetchPending;
    CanWeatherRequestKind requestKind;
    CanWeatherHttpJob *weatherJobP;
    CanWeatherHttpConnection *weatherConnectionP;
    CanWeatherHttpResult weatherResult;
    CanWeatherView view;
    CanWeatherRadarImage *radarBaseMapP;
    CanWeatherRadarImage *radarDisplayedImageP;
    CanWeatherRadarImage *radarFrames[RADAR_FRAME_COUNT];
    CanWeatherRadarDecodeJob *radarDecodeJobP;
    CanWeatherRequestKind radarDecodeKind;
    UInt32 radarFrameTimes[RADAR_FRAME_COUNT];
    UInt32 radarNextFrameTick;
    Int32 radarLocalOffsetSeconds;
    UInt16 radarFrame;
    UInt16 radarFetchFrame;
    Boolean radarTimelineReady;
    Boolean radarServerTimeKnown;
    Boolean radarLocalOffsetKnown;
    Boolean radarBaseMapAttempted;
    Boolean radarPrefetching;
    Boolean radarDecodeWasPrefetching;
    Boolean radarPlaying;
    Coord formWidth;
    Coord formHeight;
    UInt16 orientation;
    UInt16 orientationTriggerState;
    Boolean orientationTriggerChanged;
    Boolean menuActive;
    Boolean displayChangePending;
    UInt16 notifyCardNo;
    LocalID notifyDatabaseId;
    Boolean resizeNotificationRegistered;
    CanWeatherData weather;
} AppState;

#endif
