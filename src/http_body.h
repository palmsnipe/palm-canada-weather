#ifndef CANWEATHER_HTTP_BODY_H
#define CANWEATHER_HTTP_BODY_H

#include "canweather_http.h"

/* The limit includes space for the trailing NUL. A zero length hint means
   that the server did not supply a Content-Length. */
UInt16 CanWeatherAppendBody(CanWeatherHttpResult *resultP, UInt32 limit,
    UInt32 lengthHint, const UInt8 *dataP, UInt16 length);
UInt16 CanWeatherLockBody(CanWeatherHttpResult *resultP);
void CanWeatherDiscardBody(CanWeatherHttpResult *resultP);

#endif
