#include "canweather_http.h"

#define IO_CAPACITY 4096
#define REQUEST_CAPACITY 768
#define OPERATION_TIMEOUT_SECONDS 45

typedef struct BodySink {
    Char *bodyP;
    UInt32 length;
    UInt32 capacity;
    Boolean overflow;
} BodySink;

struct CanWeatherHttpConnection {
    Char host[HTTP_HOST_CAPACITY];
    UInt16 port;
    UInt16 tlsRefNum;
    UInt16 tlsProtocol;
    UInt16 netRefNum;
    NetSocketRef socket;
    UInt32 sessionId;
    Boolean netLoaded;
    Boolean netOpen;
    Boolean tlsOpen;
};

enum {
    jobStateDns = 0,
    jobStateSocket,
    jobStateConnectStart,
    jobStateConnectWait,
    jobStateTlsOpen,
    jobStateTlsHandshake,
    jobStateSend,
    jobStateRead,
    jobStateFinalize
};

struct CanWeatherHttpJob {
    CanWeatherHttpResult *resultP;
    HttpUrl url;
    HttpParser parser;
    BodySink sink;
    NetHostInfoBufType hostBuffer;
    NetSocketAddrINType address;
    UInt8 *ioP;
    Char *requestP;
    Char dateLine[HTTP_DATE_CAPACITY];
    UInt16 dateLineLength;
    UInt16 requestLength;
    UInt16 sent;
    UInt16 tlsRefNum;
    UInt16 tlsProtocol;
    UInt16 netRefNum;
    UInt16 interfaceErrors;
    UInt16 state;
    NetSocketRef socket;
    UInt32 sessionId;
    UInt32 phaseStart;
    UInt32 idleStart;
    Int32 stepTimeoutTicks;
    Int32 operationTimeoutTicks;
    Boolean netLoaded;
    Boolean netOpen;
    Boolean tlsOpen;
    Boolean keepAlive;
    Boolean reusedConnection;
    Boolean retriedConnection;
    CanWeatherHttpConnection **connectionPP;
};

static Int16 StoreBody(void *contextP, const UInt8 *dataP, UInt16 length)
{
    BodySink *sinkP = (BodySink *)contextP;
    if (sinkP->length + length >= sinkP->capacity) {
        sinkP->overflow = true;
        return 1;
    }
    MemMove(sinkP->bodyP + sinkP->length, dataP, length);
    sinkP->length += length;
    sinkP->bodyP[sinkP->length] = '\0';
    return 0;
}

static Boolean TimedOut(UInt32 startTicks, Int32 timeoutTicks)
{
    return TimGetTicks() - startTicks >= (UInt32)timeoutTicks;
}

static UInt16 HttpMonth(const Char *monthP)
{
    if (StrNCompare(monthP, "Jan", 3) == 0) return 1;
    if (StrNCompare(monthP, "Feb", 3) == 0) return 2;
    if (StrNCompare(monthP, "Mar", 3) == 0) return 3;
    if (StrNCompare(monthP, "Apr", 3) == 0) return 4;
    if (StrNCompare(monthP, "May", 3) == 0) return 5;
    if (StrNCompare(monthP, "Jun", 3) == 0) return 6;
    if (StrNCompare(monthP, "Jul", 3) == 0) return 7;
    if (StrNCompare(monthP, "Aug", 3) == 0) return 8;
    if (StrNCompare(monthP, "Sep", 3) == 0) return 9;
    if (StrNCompare(monthP, "Oct", 3) == 0) return 10;
    if (StrNCompare(monthP, "Nov", 3) == 0) return 11;
    if (StrNCompare(monthP, "Dec", 3) == 0) return 12;
    return 0;
}

static UInt16 TwoDigits(const Char *textP)
{
    return (UInt16)((textP[0] - '0') * 10 + textP[1] - '0');
}

static UInt32 ParseHttpDate(const Char *lineP)
{
    const Char *dateP;
    DateTimeType value;
    if (StrNCaselessCompare(lineP, "Date:", 5) != 0) return 0;
    dateP = lineP + 5;
    while (*dateP == ' ' || *dateP == '\t') dateP++;
    if (StrLen(dateP) < 29 || dateP[3] != ',' || dateP[4] != ' ' ||
        StrNCompare(dateP + 25, " GMT", 4) != 0) return 0;
    dateP += 5;
    MemSet(&value, sizeof(value), 0);
    value.day = TwoDigits(dateP);
    value.month = HttpMonth(dateP + 3);
    value.year = (UInt16)((dateP[7] - '0') * 1000 +
        (dateP[8] - '0') * 100 + (dateP[9] - '0') * 10 +
        dateP[10] - '0');
    value.hour = TwoDigits(dateP + 12);
    value.minute = TwoDigits(dateP + 15);
    value.second = TwoDigits(dateP + 18);
    if (value.month == 0 || value.day < 1 || value.day > 31 ||
        value.year < 1904 || value.year > 2039 ||
        value.hour < 0 || value.hour > 23 ||
        value.minute < 0 || value.minute > 59 ||
        value.second < 0 || value.second > 59) return 0;
    return TimDateTimeToSeconds(&value);
}

/* PalmTLS streams headers and does not expose Date as response metadata. */
static void ReadHttpDate(CanWeatherHttpJob *jobP, const UInt8 *dataP,
                         UInt16 length)
{
    if (jobP->parser.headersComplete || jobP->resultP->serverTime != 0)
        return;

    while (length-- != 0) {
        Char value = (Char)*dataP++;
        if (value == '\n') {
            UInt16 lineLength = jobP->dateLineLength;
            jobP->dateLineLength = 0;
            if (lineLength == 1 && jobP->dateLine[0] == '\r') return;
            if (lineLength < sizeof(jobP->dateLine)) {
                jobP->dateLine[lineLength] = '\0';
                jobP->resultP->serverTime = ParseHttpDate(jobP->dateLine);
                if (jobP->resultP->serverTime != 0) return;
            }
        } else if (jobP->dateLineLength < sizeof(jobP->dateLine)) {
            jobP->dateLine[jobP->dateLineLength++] = value;
        }
    }
}

static void SetNetworkFailure(CanWeatherHttpJob *jobP, Err error)
{
    jobP->resultP->status = canWeatherHttpNetwork;
    jobP->resultP->error = error != errNone ? error : netErrTimeout;
}

static void SetTlsFailure(CanWeatherHttpJob *jobP, Err error,
                          UInt16 status, Int16 tlsError, UInt16 netError)
{
    jobP->resultP->status = canWeatherHttpTls;
    jobP->resultP->tlsStatus = status;
    jobP->resultP->phase = jobP->state;
    jobP->resultP->tlsError = tlsError;
    jobP->resultP->netError = netError;
    jobP->resultP->error = error != errNone ? error :
        (netError != errNone ? (Err)netError : (Err)tlsError);
}

static Boolean CloseTlsSession(UInt16 tlsRefNum, UInt32 sessionId,
                               Boolean cancel)
{
    PalmTlsSessionIoResult result;
    Err error;
    if (sessionId == 0) return true;
    MemSet(&result, sizeof(result), 0);
    result.structSize = sizeof(result);
    if (cancel)
        error = PalmTlsLibSessionCancel(tlsRefNum, sessionId, &result);
    else
        error = PalmTlsLibSessionClose(tlsRefNum, sessionId, &result);
    if (error == errNone &&
        ((!cancel && result.status == palmTlsStatusOk) ||
         (cancel && result.status == palmTlsStatusCancelled)))
        return true;
    return PalmTlsLibPurgeCache(tlsRefNum) == errNone;
}

static void CloseTls(CanWeatherHttpJob *jobP, Boolean cancel)
{
    if (jobP->sessionId == 0) return;
    CloseTlsSession(jobP->tlsRefNum, jobP->sessionId,
                    cancel || !jobP->tlsOpen);
    jobP->sessionId = 0;
    jobP->tlsOpen = false;
}

static void ReleaseTransport(CanWeatherHttpJob *jobP, Boolean cancel)
{
    Err error = errNone;
    CloseTls(jobP, cancel);
    if (jobP->socket >= 0)
        NetLibSocketClose(jobP->netRefNum, jobP->socket,
                          jobP->stepTimeoutTicks, &error);
    if (jobP->netOpen) NetLibClose(jobP->netRefNum, false);
    if (jobP->netLoaded) SysLibRemove(jobP->netRefNum);
    jobP->socket = -1;
    jobP->netOpen = false;
    jobP->netLoaded = false;
}

void CanWeatherHttpCloseConnection(CanWeatherHttpConnection **connectionPP)
{
    CanWeatherHttpConnection *connectionP;
    Err error = errNone;
    Int32 timeoutTicks;
    if (connectionPP == 0 || *connectionPP == 0) return;
    connectionP = *connectionPP;
    timeoutTicks = (Int32)SysTicksPerSecond() / 2;
    if (timeoutTicks < 1) timeoutTicks = 1;
    CloseTlsSession(connectionP->tlsRefNum, connectionP->sessionId, false);
    if (connectionP->socket >= 0)
        NetLibSocketClose(connectionP->netRefNum, connectionP->socket,
                          timeoutTicks, &error);
    if (connectionP->netOpen) NetLibClose(connectionP->netRefNum, false);
    if (connectionP->netLoaded) SysLibRemove(connectionP->netRefNum);
    MemPtrFree(connectionP);
    *connectionPP = 0;
}

static Boolean ConnectionMatches(const CanWeatherHttpConnection *connectionP,
                                 const HttpUrl *urlP, UInt16 tlsRefNum,
                                 UInt16 tlsProtocol)
{
    return connectionP != 0 && connectionP->tlsOpen &&
        connectionP->socket >= 0 && connectionP->tlsRefNum == tlsRefNum &&
        connectionP->tlsProtocol == tlsProtocol &&
        connectionP->port == urlP->port &&
        StrCompare(connectionP->host, urlP->host) == 0;
}

static void AdoptConnection(CanWeatherHttpJob *jobP,
                            CanWeatherHttpConnection **connectionPP)
{
    CanWeatherHttpConnection *connectionP = *connectionPP;
    jobP->netRefNum = connectionP->netRefNum;
    jobP->socket = connectionP->socket;
    jobP->sessionId = connectionP->sessionId;
    jobP->netLoaded = connectionP->netLoaded;
    jobP->netOpen = connectionP->netOpen;
    jobP->tlsOpen = connectionP->tlsOpen;
    jobP->reusedConnection = true;
    MemPtrFree(connectionP);
    *connectionPP = 0;
}

static Boolean SaveConnection(CanWeatherHttpJob *jobP)
{
    CanWeatherHttpConnection *connectionP;
    if (!jobP->keepAlive || jobP->connectionPP == 0 ||
        !jobP->parser.connectionReusable || !jobP->tlsOpen)
        return false;
    connectionP = (CanWeatherHttpConnection *)MemPtrNew(sizeof(*connectionP));
    if (connectionP == 0) return false;
    MemSet(connectionP, sizeof(*connectionP), 0);
    StrNCopy(connectionP->host, jobP->url.host,
            sizeof(connectionP->host));
    connectionP->host[sizeof(connectionP->host) - 1] = '\0';
    connectionP->port = jobP->url.port;
    connectionP->tlsRefNum = jobP->tlsRefNum;
    connectionP->tlsProtocol = jobP->tlsProtocol;
    connectionP->netRefNum = jobP->netRefNum;
    connectionP->socket = jobP->socket;
    connectionP->sessionId = jobP->sessionId;
    connectionP->netLoaded = jobP->netLoaded;
    connectionP->netOpen = jobP->netOpen;
    connectionP->tlsOpen = jobP->tlsOpen;
    CanWeatherHttpCloseConnection(jobP->connectionPP);
    *jobP->connectionPP = connectionP;
    jobP->socket = -1;
    jobP->sessionId = 0;
    jobP->netLoaded = false;
    jobP->netOpen = false;
    jobP->tlsOpen = false;
    return true;
}

static Boolean BeginFreshTransport(CanWeatherHttpJob *jobP)
{
    Err error = SysLibFind("Net.lib", &jobP->netRefNum);
    if (error != errNone) {
        error = SysLibLoad(netLibType, netCreator, &jobP->netRefNum);
        if (error != errNone) {
            SetNetworkFailure(jobP, error);
            return false;
        }
        jobP->netLoaded = true;
    }
    error = NetLibOpen(jobP->netRefNum, &jobP->interfaceErrors);
    if (error != errNone && error != netErrAlreadyOpen) {
        SetNetworkFailure(jobP, error);
        if (jobP->netLoaded) SysLibRemove(jobP->netRefNum);
        jobP->netLoaded = false;
        return false;
    }
    jobP->netOpen = true;
    jobP->state = jobStateDns;
    jobP->phaseStart = TimGetTicks();
    return true;
}

enum {
    retryUnavailable = 0,
    retryStarted,
    retryFailed
};

static UInt16 RetryFreshConnection(CanWeatherHttpJob *jobP)
{
    if (jobP->retriedConnection) return retryUnavailable;
    ReleaseTransport(jobP, true);
    jobP->retriedConnection = true;
    jobP->reusedConnection = false;
    jobP->sent = 0;
    jobP->sink.length = 0;
    jobP->sink.overflow = false;
    jobP->resultP->bodyP[0] = '\0';
    jobP->resultP->status = canWeatherHttpOk;
    /*
     * Keep the first-attempt diagnostics until the retry either succeeds or
     * replaces them with a terminal failure. This preserves the initiating
     * TLS/NetLib evidence when bringing up the fresh transport itself fails.
     */
    MemSet(&jobP->parser, sizeof(jobP->parser), 0);
    return BeginFreshTransport(jobP) ? retryStarted : retryFailed;
}

static UInt16 FinishJob(CanWeatherHttpJob **jobPP)
{
    CanWeatherHttpJob *jobP = *jobPP;
    Boolean cancel = jobP->resultP->status == canWeatherHttpCancelled;
    if (jobP->resultP->status != canWeatherHttpOk || !SaveConnection(jobP))
        ReleaseTransport(jobP, cancel);
    if (jobP->requestP != 0) MemPtrFree(jobP->requestP);
    if (jobP->ioP != 0) MemPtrFree(jobP->ioP);
    if (jobP->resultP->status != canWeatherHttpOk &&
        jobP->resultP->bodyP != 0) {
        MemPtrFree(jobP->resultP->bodyP);
        jobP->resultP->bodyP = 0;
        jobP->resultP->bodyLength = 0;
    }
    MemPtrFree(jobP);
    *jobPP = 0;
    return canWeatherHttpFinished;
}

void CanWeatherHttpFree(CanWeatherHttpResult *resultP)
{
    if (resultP->bodyP != 0) MemPtrFree(resultP->bodyP);
    MemSet(resultP, sizeof(*resultP), 0);
}

Boolean CanWeatherHttpStart(UInt16 tlsRefNum, UInt16 tlsProtocol,
    const Char *urlTextP, UInt32 bodyCapacity,
    Boolean keepAlive, CanWeatherHttpConnection **connectionPP,
    CanWeatherHttpResult *resultP, CanWeatherHttpJob **jobPP)
{
    CanWeatherHttpJob *jobP;
    if (resultP == 0 || jobPP == 0) return false;
    *jobPP = 0;
    MemSet(resultP, sizeof(*resultP), 0);
    resultP->status = canWeatherHttpBadUrl;
    jobP = (CanWeatherHttpJob *)MemPtrNew(sizeof(*jobP));
    if (jobP == 0) {
        resultP->status = canWeatherHttpNoMemory;
        return false;
    }
    MemSet(jobP, sizeof(*jobP), 0);
    jobP->resultP = resultP;
    jobP->tlsRefNum = tlsRefNum;
    jobP->tlsProtocol = tlsProtocol;
    jobP->keepAlive = keepAlive;
    jobP->connectionPP = connectionPP;
    jobP->socket = -1;
    /* Cooperative calls must return quickly enough for the application event
       loop to service pen, key, menu, and DIA events between network steps. */
    jobP->stepTimeoutTicks = SysTicksPerSecond() / 20;
    if (jobP->stepTimeoutTicks < 1) jobP->stepTimeoutTicks = 1;
    jobP->operationTimeoutTicks =
        OPERATION_TIMEOUT_SECONDS * SysTicksPerSecond();
    if (urlTextP == 0 || bodyCapacity < 2 ||
        !HttpParseUrl(urlTextP, true, &jobP->url) ||
        !jobP->url.secure) goto failed;
    resultP->bodyP = (Char *)MemPtrNew(bodyCapacity);
    jobP->ioP = (UInt8 *)MemPtrNew(IO_CAPACITY);
    jobP->requestP = (Char *)MemPtrNew(REQUEST_CAPACITY);
    if (resultP->bodyP == 0 || jobP->ioP == 0 || jobP->requestP == 0) {
        resultP->status = canWeatherHttpNoMemory;
        goto failed;
    }
    resultP->bodyP[0] = '\0';
    jobP->sink.bodyP = resultP->bodyP;
    jobP->sink.capacity = bodyCapacity;
    jobP->requestLength = HttpBuildGetRequest(&jobP->url,
        0, 0, keepAlive, jobP->requestP, REQUEST_CAPACITY);
    if (jobP->requestLength == 0) goto failed;
    if (connectionPP != 0 && *connectionPP != 0) {
        if (ConnectionMatches(*connectionPP, &jobP->url, tlsRefNum,
                              tlsProtocol)) {
            AdoptConnection(jobP, connectionPP);
            jobP->state = jobStateSend;
            jobP->phaseStart = TimGetTicks();
            resultP->status = canWeatherHttpOk;
            *jobPP = jobP;
            return true;
        }
        CanWeatherHttpCloseConnection(connectionPP);
    }
    if (!BeginFreshTransport(jobP)) goto failed;
    resultP->status = canWeatherHttpOk;
    *jobPP = jobP;
    return true;

failed:
    *jobPP = jobP;
    FinishJob(jobPP);
    return false;
}

void CanWeatherHttpCancel(CanWeatherHttpJob **jobPP)
{
    if (jobPP == 0 || *jobPP == 0) return;
    (*jobPP)->resultP->status = canWeatherHttpCancelled;
    FinishJob(jobPP);
}

UInt16 CanWeatherHttpStep(CanWeatherHttpJob **jobPP)
{
    CanWeatherHttpJob *jobP;
    CanWeatherHttpResult *resultP;
    Err error = errNone;
    if (jobPP == 0 || *jobPP == 0) return canWeatherHttpFinished;
    jobP = *jobPP;
    resultP = jobP->resultP;
    EvtResetAutoOffTimer();
    switch (jobP->state) {
        case jobStateDns: {
            NetHostInfoPtr hostInfoP = NetLibGetHostByName(jobP->netRefNum,
                jobP->url.host, &jobP->hostBuffer, jobP->stepTimeoutTicks,
                &error);
            if (hostInfoP != 0 && hostInfoP->addrListP != 0 &&
                hostInfoP->addrListP[0] != 0) {
                MemSet(&jobP->address, sizeof(jobP->address), 0);
                jobP->address.family = netSocketAddrINET;
                jobP->address.port = NetHToNS(jobP->url.port);
                MemMove(&jobP->address.addr, hostInfoP->addrListP[0],
                        sizeof(jobP->address.addr));
                jobP->state = jobStateSocket;
                return canWeatherHttpRunning;
            }
            if ((error == netErrTimeout || error == netErrWouldBlock) &&
                !TimedOut(jobP->phaseStart, jobP->operationTimeoutTicks))
                return canWeatherHttpRunning;
            SetNetworkFailure(jobP, error);
            return FinishJob(jobPP);
        }
        case jobStateSocket:
            jobP->socket = NetLibSocketOpen(jobP->netRefNum,
                netSocketAddrINET, netSocketTypeStream, 0,
                jobP->stepTimeoutTicks, &error);
            if (jobP->socket < 0) {
                SetNetworkFailure(jobP, error);
                return FinishJob(jobPP);
            }
            jobP->state = jobStateConnectStart;
            jobP->phaseStart = TimGetTicks();
            return canWeatherHttpRunning;
        case jobStateConnectStart: {
            Int16 enabled = 1;
            Int16 connected;
            if (NetLibSocketOptionSet(jobP->netRefNum, jobP->socket,
                    netSocketOptLevelSocket, netSocketOptSockNonBlocking,
                    &enabled, sizeof(enabled), jobP->stepTimeoutTicks,
                    &error) < 0) {
                SetNetworkFailure(jobP, error);
                return FinishJob(jobPP);
            }
            connected = NetLibSocketConnect(jobP->netRefNum, jobP->socket,
                (NetSocketAddrType *)&jobP->address, sizeof(jobP->address),
                jobP->stepTimeoutTicks, &error);
            if (connected == 0) {
                Int16 disabled = 0;
                NetLibSocketOptionSet(jobP->netRefNum, jobP->socket,
                    netSocketOptLevelSocket, netSocketOptSockNonBlocking,
                    &disabled, sizeof(disabled), jobP->stepTimeoutTicks,
                    &error);
                jobP->state = jobStateTlsOpen;
                jobP->phaseStart = TimGetTicks();
            } else if (error == netErrWouldBlock ||
                       error == netErrAlreadyInProgress) {
                jobP->state = jobStateConnectWait;
            } else {
                SetNetworkFailure(jobP, error);
                return FinishJob(jobPP);
            }
            return canWeatherHttpRunning;
        }
        case jobStateConnectWait: {
            NetFDSetType writeSet;
            NetFDSetType exceptSet;
            Int16 selected;
            netFDZero(&writeSet);
            netFDZero(&exceptSet);
            netFDSet(jobP->socket, &writeSet);
            netFDSet(jobP->socket, &exceptSet);
            selected = NetLibSelect(jobP->netRefNum, jobP->socket + 1, 0,
                &writeSet, &exceptSet, jobP->stepTimeoutTicks, &error);
            if (selected > 0) {
                Err socketError = errNone;
                Err optionError = errNone;
                UInt16 errorSize = sizeof(socketError);
                Int16 disabled = 0;
                if (NetLibSocketOptionGet(jobP->netRefNum, jobP->socket,
                        netSocketOptLevelSocket, netSocketOptSockErrorStatus,
                        &socketError, &errorSize, jobP->stepTimeoutTicks,
                        &optionError) < 0 || socketError != errNone) {
                    SetNetworkFailure(jobP, optionError != errNone ?
                        optionError : socketError);
                    return FinishJob(jobPP);
                }
                NetLibSocketOptionSet(jobP->netRefNum, jobP->socket,
                    netSocketOptLevelSocket, netSocketOptSockNonBlocking,
                    &disabled, sizeof(disabled), jobP->stepTimeoutTicks,
                    &optionError);
                jobP->state = jobStateTlsOpen;
                jobP->phaseStart = TimGetTicks();
                return canWeatherHttpRunning;
            }
            if ((selected == 0 || error == netErrTimeout) &&
                !TimedOut(jobP->phaseStart, jobP->operationTimeoutTicks))
                return canWeatherHttpRunning;
            SetNetworkFailure(jobP, error);
            return FinishJob(jobPP);
        }
        case jobStateTlsOpen: {
            PalmTlsSessionOpenParams params;
            PalmTlsSessionOpenResult tlsResult;
            MemSet(&params, sizeof(params), 0);
            MemSet(&tlsResult, sizeof(tlsResult), 0);
            params.structSize = sizeof(params);
            params.netRefNum = jobP->netRefNum;
            params.socket = jobP->socket;
            params.verifyMode = palmTlsVerifyNone;
            params.protocol = jobP->tlsProtocol;
            params.hostnameP = jobP->url.host;
            params.timeoutTicks = jobP->stepTimeoutTicks;
            params.options = PALM_TLS_SESSION_COOPERATIVE;
            if (!jobP->retriedConnection)
                params.options |= PALM_TLS_SESSION_ALLOW_RESUME;
            tlsResult.structSize = sizeof(tlsResult);
            error = PalmTlsLibSessionOpen(jobP->tlsRefNum, &params,
                                          &tlsResult);
            jobP->sessionId = tlsResult.sessionId;
            if (error != errNone || (tlsResult.status != palmTlsStatusOk &&
                    tlsResult.status != palmTlsStatusWouldBlock)) {
                UInt16 retry = RetryFreshConnection(jobP);
                if (retry == retryStarted) return canWeatherHttpRunning;
                if (retry == retryFailed) return FinishJob(jobPP);
                SetTlsFailure(jobP, error, tlsResult.status,
                              tlsResult.tlsError, tlsResult.netError);
                return FinishJob(jobPP);
            }
            if (tlsResult.status == palmTlsStatusOk) {
                jobP->tlsOpen = true;
                jobP->state = jobStateSend;
            } else jobP->state = jobStateTlsHandshake;
            return canWeatherHttpRunning;
        }
        case jobStateTlsHandshake: {
            PalmTlsSessionIoParams params;
            PalmTlsSessionOpenResult tlsResult;
            MemSet(&params, sizeof(params), 0);
            MemSet(&tlsResult, sizeof(tlsResult), 0);
            params.structSize = sizeof(params);
            params.sessionId = jobP->sessionId;
            params.timeoutTicks = jobP->stepTimeoutTicks;
            params.options = PALM_TLS_IO_COOPERATIVE;
            tlsResult.structSize = sizeof(tlsResult);
            error = PalmTlsLibSessionHandshake(jobP->tlsRefNum, &params,
                                                &tlsResult);
            if (error != errNone || (tlsResult.status != palmTlsStatusOk &&
                    tlsResult.status != palmTlsStatusWouldBlock)) {
                UInt16 retry = RetryFreshConnection(jobP);
                if (retry == retryStarted) return canWeatherHttpRunning;
                if (retry == retryFailed) return FinishJob(jobPP);
                SetTlsFailure(jobP, error, tlsResult.status,
                              tlsResult.tlsError, tlsResult.netError);
                return FinishJob(jobPP);
            }
            if (tlsResult.status == palmTlsStatusOk) {
                jobP->tlsOpen = true;
                jobP->state = jobStateSend;
            } else if (TimedOut(jobP->phaseStart,
                               jobP->operationTimeoutTicks)) {
                UInt16 retry = RetryFreshConnection(jobP);
                if (retry == retryStarted) return canWeatherHttpRunning;
                if (retry == retryFailed) return FinishJob(jobPP);
                SetTlsFailure(jobP, netErrTimeout, tlsResult.status,
                              tlsResult.tlsError, tlsResult.netError);
                return FinishJob(jobPP);
            }
            return canWeatherHttpRunning;
        }
        case jobStateSend: {
            PalmTlsSessionIoParams params;
            PalmTlsSessionIoResult tlsResult;
            MemSet(&params, sizeof(params), 0);
            MemSet(&tlsResult, sizeof(tlsResult), 0);
            params.structSize = sizeof(params);
            params.sessionId = jobP->sessionId;
            params.bufferP = jobP->requestP + jobP->sent;
            params.length = jobP->requestLength - jobP->sent;
            params.timeoutTicks = jobP->stepTimeoutTicks;
            params.options = PALM_TLS_IO_COOPERATIVE;
            tlsResult.structSize = sizeof(tlsResult);
            error = PalmTlsLibSessionWrite(jobP->tlsRefNum, &params,
                                            &tlsResult);
            jobP->sent += (UInt16)tlsResult.transferred;
            if (error != errNone || (tlsResult.status != palmTlsStatusOk &&
                    tlsResult.status != palmTlsStatusWouldBlock)) {
                UInt16 retry = RetryFreshConnection(jobP);
                if (retry == retryStarted) return canWeatherHttpRunning;
                if (retry == retryFailed) return FinishJob(jobPP);
                SetTlsFailure(jobP, error, tlsResult.status,
                              tlsResult.tlsError, tlsResult.netError);
                return FinishJob(jobPP);
            }
            if (jobP->sent == jobP->requestLength) {
                HttpParserInit(&jobP->parser, 0, StoreBody, &jobP->sink);
                jobP->dateLineLength = 0;
                resultP->serverTime = 0;
                jobP->state = jobStateRead;
                jobP->idleStart = TimGetTicks();
            } else if (TimedOut(jobP->phaseStart,
                               jobP->operationTimeoutTicks)) {
                UInt16 retry = RetryFreshConnection(jobP);
                if (retry == retryStarted) return canWeatherHttpRunning;
                if (retry == retryFailed) return FinishJob(jobPP);
                SetTlsFailure(jobP, netErrTimeout, tlsResult.status,
                              tlsResult.tlsError, tlsResult.netError);
                return FinishJob(jobPP);
            }
            return canWeatherHttpRunning;
        }
        case jobStateRead: {
            PalmTlsSessionIoParams params;
            PalmTlsSessionIoResult tlsResult;
            Boolean eof;
            MemSet(&params, sizeof(params), 0);
            MemSet(&tlsResult, sizeof(tlsResult), 0);
            params.structSize = sizeof(params);
            params.sessionId = jobP->sessionId;
            params.bufferP = jobP->ioP;
            params.length = IO_CAPACITY;
            params.timeoutTicks = jobP->stepTimeoutTicks;
            params.options = PALM_TLS_IO_COOPERATIVE;
            tlsResult.structSize = sizeof(tlsResult);
            error = PalmTlsLibSessionRead(jobP->tlsRefNum, &params,
                                           &tlsResult);
            eof = tlsResult.transferred == 0 &&
                  tlsResult.status == palmTlsStatusOk;
            if (error != errNone || (tlsResult.status != palmTlsStatusOk &&
                    tlsResult.status != palmTlsStatusWouldBlock)) {
                if (!jobP->parser.statusLineParsed &&
                    jobP->parser.headerLength == 0) {
                    UInt16 retry = RetryFreshConnection(jobP);
                    if (retry == retryStarted) return canWeatherHttpRunning;
                    if (retry == retryFailed) return FinishJob(jobPP);
                }
                SetTlsFailure(jobP, error, tlsResult.status,
                              tlsResult.tlsError, tlsResult.netError);
                return FinishJob(jobPP);
            }
            if (tlsResult.transferred != 0) {
                jobP->idleStart = TimGetTicks();
                ReadHttpDate(jobP, jobP->ioP, (UInt16)tlsResult.transferred);
                if (HttpParserFeed(&jobP->parser, jobP->ioP,
                        (UInt16)tlsResult.transferred) != httpOk) {
                    resultP->status = jobP->sink.overflow ?
                        canWeatherHttpTooLarge : canWeatherHttpProtocol;
                    resultP->error = jobP->parser.parseStatus;
                    return FinishJob(jobPP);
                }
            }
            if (jobP->parser.connectionComplete || eof) {
                if (eof && !jobP->parser.statusLineParsed &&
                    jobP->parser.headerLength == 0) {
                    UInt16 retry = RetryFreshConnection(jobP);
                    if (retry == retryStarted) return canWeatherHttpRunning;
                    if (retry == retryFailed) return FinishJob(jobPP);
                }
                if (!jobP->parser.connectionComplete &&
                    HttpParserFinish(&jobP->parser) != httpOk) {
                    resultP->status = canWeatherHttpProtocol;
                    resultP->error = jobP->parser.parseStatus;
                    return FinishJob(jobPP);
                }
                jobP->state = jobStateFinalize;
            } else if (TimedOut(jobP->idleStart,
                               jobP->operationTimeoutTicks)) {
                UInt16 retry = RetryFreshConnection(jobP);
                if (retry == retryStarted) return canWeatherHttpRunning;
                if (retry == retryFailed) return FinishJob(jobPP);
                SetTlsFailure(jobP, netErrTimeout, tlsResult.status,
                              tlsResult.tlsError, tlsResult.netError);
                return FinishJob(jobPP);
            }
            return canWeatherHttpRunning;
        }
        case jobStateFinalize:
            resultP->httpStatus = jobP->parser.statusCode;
            resultP->bodyLength = jobP->sink.length;
            if (jobP->parser.statusCode != 200)
                resultP->status = canWeatherHttpProtocol;
            else
                resultP->status = canWeatherHttpOk;
            return FinishJob(jobPP);
        default:
            resultP->status = canWeatherHttpProtocol;
            resultP->error = sysErrParamErr;
            return FinishJob(jobPP);
    }
}
