#ifndef CANWEATHER_HTTP_H
#define CANWEATHER_HTTP_H

#include <PalmOS.h>
#define PALMOS 1
#include "http.h"
#include "palm_tls.h"

typedef enum CanWeatherHttpStatus {
    canWeatherHttpOk = 0,
    canWeatherHttpBadUrl,
    canWeatherHttpNoMemory,
    canWeatherHttpNetwork,
    canWeatherHttpTls,
    canWeatherHttpProtocol,
    canWeatherHttpTooLarge,
    canWeatherHttpCancelled
} CanWeatherHttpStatus;

typedef struct CanWeatherHttpResult {
    UInt16 status;
    UInt16 httpStatus;
    UInt16 tlsStatus;
    UInt16 phase;
    Int16 tlsError;
    UInt16 netError;
    Err error;
    UInt32 serverTime;
    Char *bodyP;
    UInt32 bodyLength;
} CanWeatherHttpResult;

typedef struct CanWeatherHttpJob CanWeatherHttpJob;
typedef struct CanWeatherHttpConnection CanWeatherHttpConnection;

typedef enum CanWeatherHttpStepResult {
    canWeatherHttpRunning = 0,
    canWeatherHttpFinished = 1
} CanWeatherHttpStepResult;

/* Start retains resultP until the job finishes. Step and Cancel release the
   job and clear *jobPP; a successful body remains owned by resultP. */
Boolean CanWeatherHttpStart(UInt16 tlsRefNum, UInt16 tlsProtocol,
    const Char *urlTextP, UInt32 bodyCapacity,
    Boolean keepAlive, CanWeatherHttpConnection **connectionPP,
    CanWeatherHttpResult *resultP, CanWeatherHttpJob **jobPP);
UInt16 CanWeatherHttpStep(CanWeatherHttpJob **jobPP);
void CanWeatherHttpCancel(CanWeatherHttpJob **jobPP);
void CanWeatherHttpCloseConnection(CanWeatherHttpConnection **connectionPP);
void CanWeatherHttpFree(CanWeatherHttpResult *resultP);

#endif
