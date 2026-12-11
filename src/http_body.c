#include "http_body.h"

/* Leave the handle movable between reads so the heap can compact while TLS
   and the radar cache are active. Allocate fixed-length responses once. */
UInt16 CanWeatherAppendBody(CanWeatherHttpResult *resultP, UInt32 limit,
    UInt32 lengthHint, const UInt8 *dataP, UInt16 length)
{
    UInt32 needed;
    UInt32 capacity;
    Char *bodyP;
    if (lengthHint >= limit || resultP->bodyLength >= limit ||
        length >= limit - resultP->bodyLength)
        return canWeatherHttpTooLarge;
    needed = resultP->bodyLength + length + 1;
    capacity = resultP->bodyH ? MemHandleSize(resultP->bodyH) : 0;
    if (needed > capacity) {
        UInt32 size = capacity ? capacity * 2 :
            (lengthHint ? lengthHint + 1 : 1024);
        if (size < needed) size = needed;
        if (size > limit) size = limit;
        if (resultP->bodyH == 0) {
            resultP->bodyH = MemHandleNew(size);
            if (resultP->bodyH == 0) return canWeatherHttpNoMemory;
        } else if (MemHandleResize(resultP->bodyH, size) != errNone &&
                   (size == needed ||
                    MemHandleResize(resultP->bodyH, needed) != errNone)) {
            /* A fragmented heap may fit the data but not the spare room. */
            return canWeatherHttpNoMemory;
        }
    }
    bodyP = MemHandleLock(resultP->bodyH);
    if (bodyP == 0) return canWeatherHttpNoMemory;
    MemMove(bodyP + resultP->bodyLength, dataP, length);
    resultP->bodyLength += length;
    MemHandleUnlock(resultP->bodyH);
    return canWeatherHttpOk;
}

UInt16 CanWeatherLockBody(CanWeatherHttpResult *resultP)
{
    UInt32 size = resultP->bodyLength + 1;
    if (resultP->bodyH == 0) {
        resultP->bodyH = MemHandleNew(size);
        if (resultP->bodyH == 0) return canWeatherHttpNoMemory;
    } else if (size < MemHandleSize(resultP->bodyH)) {
        /* Shrinking is optional. Keep the larger handle if it fails. */
        MemHandleResize(resultP->bodyH, size);
    }
    resultP->bodyP = MemHandleLock(resultP->bodyH);
    if (resultP->bodyP == 0) return canWeatherHttpNoMemory;
    resultP->bodyP[resultP->bodyLength] = '\0';
    return canWeatherHttpOk;
}

void CanWeatherDiscardBody(CanWeatherHttpResult *resultP)
{
    if (resultP->bodyP != 0) MemHandleUnlock(resultP->bodyH);
    if (resultP->bodyH != 0) MemHandleFree(resultP->bodyH);
    resultP->bodyH = 0;
    resultP->bodyP = 0;
    resultP->bodyLength = 0;
}

void CanWeatherHttpFree(CanWeatherHttpResult *resultP)
{
    CanWeatherDiscardBody(resultP);
    MemSet(resultP, sizeof(*resultP), 0);
}
