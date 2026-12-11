#include <PalmOS.h>

#define PALMOS 1
#include "palm_tls.h"
#include "canweather_http.h"
#include "canweather_parser.h"
#include "canweather_state.h"
#include "city_search.h"
#include "current_view.h"
#include "forecast_view.h"
#include "radar_image.h"
#include "radar_view.h"
#include "resource.h"

#define WEATHER_URL_PREFIX "https://api.weather.gc.ca/collections/citypageweather-realtime/items/"
#define BASEMAP_URL_PREFIX "https://maps.geogratis.gc.ca/wms/CBMT"
#define WEATHER_BODY_CAPACITY 49152UL
#define RADAR_BODY_CAPACITY 61440UL
#define RADAR_FRAME_SECONDS 360UL
#define RADAR_PLAY_TICKS 1
#define RADAR_DECODE_ROWS_PER_STEP 8
#define PRACTICALLY_UNBOUNDED_FORM_EXTENT 4096

static void SwitchView(AppState *stateP, CanWeatherView view);
static void QueueFetch(AppState *stateP, CanWeatherRequestKind kind);
static void RequestRadarFrame(AppState *stateP, UInt16 frame,
                              Boolean refresh);
static void StartNextRadarPrefetch(AppState *stateP);
static void AdvanceRadarDecode(AppState *stateP);

static Boolean HasDynamicInputArea(void)
{
    UInt32 version = 0;
    UInt32 flags = 0;
    if (FtrGet(pinCreator, pinFtrAPIVersion, &version) != errNone ||
        version < pinAPIVersion1_0)
        return false;
    if (version >= pinAPIVersion1_1 &&
        FtrGet(sysFtrCreator, sysFtrNumInputAreaFlags, &flags) == errNone)
        return (flags & grfFtrInputAreaFlagDynamic) != 0;
    return true;
}

static Boolean UsesLegacyDynamicInputArea(void)
{
    UInt32 version = 0;
    return FtrGet(pinCreator, pinFtrAPIVersion, &version) == errNone &&
        version >= pinAPIVersion1_0 && version < pinAPIVersion1_1;
}

static Boolean SupportsOrientation(void)
{
    UInt32 version = 0;
    return FtrGet(pinCreator, pinFtrAPIVersion, &version) == errNone &&
        version >= pinAPIVersion1_1;
}

static void EnableOrientationSupport(AppState *stateP)
{
    if (!SupportsOrientation()) return;
    stateP->orientation = SysGetOrientation();
    stateP->orientationTriggerState = SysGetOrientationTriggerState();
    if (stateP->orientationTriggerState != sysOrientationTriggerEnabled) {
        SysSetOrientationTriggerState(sysOrientationTriggerEnabled);
        stateP->orientationTriggerChanged = true;
    }
}

static void RestoreOrientationSupport(AppState *stateP)
{
    if (!stateP->orientationTriggerChanged) return;
    SysSetOrientationTriggerState(stateP->orientationTriggerState);
    stateP->orientationTriggerChanged = false;
}

static void RestoreTrackedOrientation(AppState *stateP)
{
    if (!SupportsOrientation() ||
        SysGetOrientation() == stateP->orientation)
        return;
    SysSetOrientation(stateP->orientation);
}

static Err DisplayResizedNotification(SysNotifyParamType *notifyParamsP)
{
    EventType event;
    (void)notifyParamsP;
    MemSet(&event, sizeof(event), 0);
    event.eType = winDisplayChangedEvent;
    EvtAddUniqueEventToQueue(&event, 0, true);
    return errNone;
}

static void RegisterResizeNotification(AppState *stateP)
{
    /* PINS 1.1 posts winDisplayChangedEvent itself; only 1.0 needs the
       notification bridge. */
    if (!UsesLegacyDynamicInputArea() ||
        SysCurAppDatabase(&stateP->notifyCardNo,
                          &stateP->notifyDatabaseId) != errNone)
        return;
    if (SysNotifyRegister(stateP->notifyCardNo, stateP->notifyDatabaseId,
            sysNotifyDisplayResizedEvent, DisplayResizedNotification,
            sysNotifyNormalPriority, 0) == errNone)
        stateP->resizeNotificationRegistered = true;
}

static void UnregisterResizeNotification(AppState *stateP)
{
    if (!stateP->resizeNotificationRegistered) return;
    SysNotifyUnregister(stateP->notifyCardNo, stateP->notifyDatabaseId,
        sysNotifyDisplayResizedEvent, sysNotifyNormalPriority);
    stateP->resizeNotificationRegistered = false;
}

static void GetUsableDisplayExtent(Coord *widthP, Coord *heightP)
{
    Coord width;
    Coord height;
    WinGetDisplayExtent(&width, &height);
    if (HasDynamicInputArea() &&
        PINGetInputAreaState() == pinInputAreaClosed) {
        UInt32 screenWidth = 0;
        UInt32 screenHeight = 0;
        UInt32 density = kDensityLow;
        UInt32 statusVisible = 0;
        union {
            UInt32 packed;
            UInt16 dimensions[2];
        } statusBounds;
        statusBounds.packed = 0;
        if (WinScreenGetAttribute(winScreenWidth, &screenWidth) == errNone &&
            WinScreenGetAttribute(winScreenHeight, &screenHeight) == errNone &&
            WinScreenGetAttribute(winScreenDensity, &density) == errNone &&
            density != 0) {
            if (width > height && screenWidth < screenHeight) {
                UInt32 portraitWidth = screenWidth;
                screenWidth = screenHeight;
                screenHeight = portraitWidth;
            }
            Coord expandedWidth =
                (Coord)(screenWidth * kDensityLow / density);
            Coord expandedHeight =
                (Coord)(screenHeight * kDensityLow / density);
            if (StatGetAttribute(statAttrBarVisible, &statusVisible) ==
                    errNone && statusVisible != 0 &&
                StatGetAttribute(statAttrDimension, &statusBounds.packed) ==
                    errNone) {
                Coord barWidth = (Coord)statusBounds.dimensions[0];
                Coord barHeight = (Coord)statusBounds.dimensions[1];
                /* The control bar is horizontal in portrait and vertical in
                   landscape. Its bounds use the active coordinate system. */
                if (barHeight > barWidth && expandedWidth > barWidth)
                    expandedWidth -= barWidth;
                else if (expandedHeight > barHeight)
                    expandedHeight -= barHeight;
            }
            if (expandedWidth > width) width = expandedWidth;
            if (expandedHeight > height) height = expandedHeight;
        }
    }
    *widthP = width;
    *heightP = height;
}

static void ConfigureDynamicInputArea(FormType *formP)
{
    RectangleType designBounds;
    WinHandle windowH;
    if (!HasDynamicInputArea()) return;
    FrmSetDIAPolicyAttr(formP, frmDIAPolicyCustom);
    FrmGetFormBounds(formP, &designBounds);
    windowH = FrmGetWindowHandle(formP);
    WinSetConstraintsSize(windowH, designBounds.extent.y,
        designBounds.extent.y, PRACTICALLY_UNBOUNDED_FORM_EXTENT,
        designBounds.extent.x, designBounds.extent.x,
        PRACTICALLY_UNBOUNDED_FORM_EXTENT);
    if (UsesLegacyDynamicInputArea())
        PINSetInputTriggerState(pinInputTriggerEnabled);
}

static void SetObjectBounds(FormType *formP, UInt16 id, Coord x, Coord y,
                            Coord width, Coord height)
{
    RectangleType bounds;
    UInt16 index = FrmGetObjectIndex(formP, id);
    RctSetRectangle(&bounds, x, y, width, height);
    FrmSetObjectBounds(formP, index, &bounds);
}

static void LayoutForm(AppState *stateP)
{
    FormType *formP = FrmGetActiveForm();
    Coord width = stateP->formWidth;
    Coord height = stateP->formHeight;
    RectangleType formBounds;
    WinHandle windowH;
    RctSetRectangle(&formBounds, 0, 0, width, height);
    windowH = FrmGetWindowHandle(formP);
    WinSetWindowBounds(windowH, &formBounds);
    if (stateP->view == canWeatherViewCurrent) {
        SetObjectBounds(formP, CurrentGadget, 3, 18, width - 6,
                        height - 21);
        SetObjectBounds(formP, CurrentDetailsButton, width - 17, 1,
                        14, 12);
    } else if (stateP->view == canWeatherViewRadar) {
        SetObjectBounds(formP, RadarGadget, 3, 18, width - 6,
                        height - 39);
        SetObjectBounds(formP, RadarTimeSlider, 3, height - 21,
                        width - 46, 15);
        SetObjectBounds(formP, RadarPlayButton, width - 42, height - 20,
                        39, 14);
    } else if (stateP->view == canWeatherViewForecast) {
        SetObjectBounds(formP, ForecastGadget, 3, 18, width - 11,
                        height - 20);
        SetObjectBounds(formP, ForecastScrollBar, width - 8, 18, 7,
                        height - 20);
    } else if (stateP->view == canWeatherViewCity) {
        SetObjectBounds(formP, CitySearchLabel, 3, 20, 24, 11);
        SetObjectBounds(formP, CitySearchField, 29, 18, width - 95, 14);
        SetObjectBounds(formP, CitySearchButton, width - 62, 18, 48, 14);
        SetObjectBounds(formP, CityStatusLabel, 4, 36, width - 8, 11);
        SetObjectBounds(formP, CityResultsList, 3, 49, width - 6,
                        height - 94);
        SetObjectBounds(formP, CitySelectionGadget, 3, height - 44,
                        width - 6, 23);
        SetObjectBounds(formP, CityUseButton, (width - 54) / 2,
                        height - 18, 54, 14);
    }
}

static Boolean WeatherGadgetHandler(FormGadgetTypeInCallback *gadgetP,
                                    UInt16 command, void *paramP)
{
    AppState *stateP = (AppState *)gadgetP->data;
    (void)paramP;
    if (command == formGadgetDrawCmd && stateP != 0) {
        if (gadgetP->id == CurrentGadget)
            CanWeatherDrawCurrent(&gadgetP->rect, &stateP->weather,
                                  stateP->loading);
        else if (gadgetP->id == RadarGadget) {
            CanWeatherDrawRadar(&gadgetP->rect, stateP->weather.city,
                stateP->radarBaseMapP,
                stateP->radarFrames[stateP->radarFrame],
                stateP->radarTimelineReady ?
                    stateP->radarFrameTimes[stateP->radarFrame] : 0,
                stateP->radarLocalOffsetSeconds,
                stateP->radarLocalOffsetKnown, stateP->loading);
            stateP->radarDisplayedImageP = stateP->loading ? 0 :
                stateP->radarFrames[stateP->radarFrame];
        } else if (gadgetP->id == CitySelectionGadget) {
            CanWeatherDrawCitySelection(stateP, &gadgetP->rect);
        } else
            CanWeatherDrawForecast(&gadgetP->rect, &stateP->weather,
                                   stateP->forecastOffset);
        return true;
    }
    if (command == formGadgetEraseCmd) {
        WinEraseRectangle(&gadgetP->rect, 0);
        return true;
    }
    return false;
}

static void ConfigureGadget(AppState *stateP)
{
    FormType *formP = FrmGetActiveForm();
    UInt16 index = FrmGetObjectIndex(formP, CurrentGadget);
    FrmSetGadgetData(formP, index, stateP);
    FrmSetGadgetHandler(formP, index, WeatherGadgetHandler);
    index = FrmGetObjectIndex(formP, ForecastGadget);
    FrmSetGadgetData(formP, index, stateP);
    FrmSetGadgetHandler(formP, index, WeatherGadgetHandler);
    index = FrmGetObjectIndex(formP, RadarGadget);
    FrmSetGadgetData(formP, index, stateP);
    FrmSetGadgetHandler(formP, index, WeatherGadgetHandler);
    index = FrmGetObjectIndex(formP, CitySelectionGadget);
    FrmSetGadgetData(formP, index, stateP);
    FrmSetGadgetHandler(formP, index, WeatherGadgetHandler);
}

static Err OpenLibraries(AppState *stateP)
{
    UInt32 capabilities;
    Err error = SysLibFind(PALM_TLS_LIB_NAME, &stateP->tlsRefNum);
    if (error != errNone) {
        error = SysLibLoad(sysFileTLibrary, PALM_TLS_LIB_CREATOR,
                           &stateP->tlsRefNum);
        if (error != errNone) return error;
        stateP->tlsLoaded = true;
    }
    error = PalmTlsLibOpen(stateP->tlsRefNum);
    if (error != errNone) return error;
    stateP->tlsOpen = true;
    error = PalmTlsLibGetCapabilities(stateP->tlsRefNum, &capabilities);
    if (error != errNone) return error;
    if ((capabilities & PALM_TLS_CAP_TLS_1_2) != 0)
        stateP->tlsProtocol = palmTlsProtocolTls12;
    else if ((capabilities & PALM_TLS_CAP_TLS_1_3) != 0)
        stateP->tlsProtocol = palmTlsProtocolTls13;
    else return sysErrParamErr;

    return errNone;
}

static void CloseLibraries(AppState *stateP)
{
    if (stateP->tlsOpen) PalmTlsLibClose(stateP->tlsRefNum);
    if (stateP->tlsLoaded) SysLibRemove(stateP->tlsRefNum);
}

static void UpdateRadarControls(AppState *stateP)
{
    FormType *formP = FrmGetActiveForm();
    ControlType *sliderP = FrmGetObjectPtr(formP,
        FrmGetObjectIndex(formP, RadarTimeSlider));
    ControlType *buttonP = FrmGetObjectPtr(formP,
        FrmGetObjectIndex(formP, RadarPlayButton));
    const Char *labelP = stateP->radarPlaying ? "Pause" : "Play";
    UInt16 value;
    CtlGetSliderValues(sliderP, 0, 0, 0, &value);
    if (value != stateP->radarFrame)
        CtlSetSliderValues(sliderP, 0, 0, 0, &stateP->radarFrame);
    if (StrCompare(CtlGetLabel(buttonP), labelP) != 0)
        CtlSetLabel(buttonP, labelP);
}

static void RedrawRadarView(AppState *stateP)
{
    FormType *formP;
    UInt16 gadgetIndex;
    RectangleType bounds;
    CanWeatherRadarImage *imageP;
    if (stateP->view != canWeatherViewRadar) return;
    imageP = stateP->radarFrames[stateP->radarFrame];
    /* Keep the last complete frame, timestamp and slider together while
       playback waits for the network. The next frame can still draw a diff. */
    if (stateP->loading && stateP->radarPlaying && imageP == 0 &&
        stateP->radarDisplayedImageP != 0) return;
    if (!stateP->loading && imageP != 0 &&
        stateP->radarDisplayedImageP == imageP) {
        UpdateRadarControls(stateP);
        return;
    }
    formP = FrmGetActiveForm();
    gadgetIndex = FrmGetObjectIndex(formP, RadarGadget);
    FrmGetObjectBounds(formP, gadgetIndex, &bounds);
    if (!stateP->loading && imageP != 0 &&
        CanWeatherDrawRadarTransition(&bounds, stateP->weather.city,
            stateP->radarBaseMapP, stateP->radarDisplayedImageP, imageP,
            stateP->radarFrameTimes[stateP->radarFrame],
            stateP->radarLocalOffsetSeconds,
            stateP->radarLocalOffsetKnown)) {
        stateP->radarDisplayedImageP = imageP;
        UpdateRadarControls(stateP);
        return;
    }
    CanWeatherDrawRadar(&bounds, stateP->weather.city,
        stateP->radarBaseMapP,
        imageP,
        stateP->radarTimelineReady ?
            stateP->radarFrameTimes[stateP->radarFrame] : 0,
        stateP->radarLocalOffsetSeconds,
        stateP->radarLocalOffsetKnown, stateP->loading);
    stateP->radarDisplayedImageP = stateP->loading ? 0 : imageP;
    UpdateRadarControls(stateP);
}

static void RedrawActiveForm(AppState *stateP)
{
    FormType *formP = FrmGetActiveForm();
    ConfigureGadget(stateP);
    if (stateP->view == canWeatherViewForecast)
        CanWeatherUpdateForecastScrollBar(&stateP->weather,
                                          &stateP->forecastOffset);
    if (stateP->view == canWeatherViewRadar)
        UpdateRadarControls(stateP);
    FrmDrawForm(formP);
}

static void ShowRequestError(const CanWeatherHttpResult *resultP)
{
    Char errorText[16];
    Char detailText[48];
    const Char *phaseP = "";
    UInt16 value = resultP->error != errNone ? (UInt16)resultP->error :
        (resultP->httpStatus != 0 ? resultP->httpStatus : resultP->status);
    StrPrintF(errorText, "%u", value);
    switch (resultP->phase) {
        case 4: phaseP = "TLS open"; break;
        case 5: phaseP = "Handshake"; break;
        case 6: phaseP = "Send"; break;
        case 7: phaseP = "Receive"; break;
    }
    if (resultP->status == canWeatherHttpTls)
        StrPrintF(detailText, "%s: status %u, TLS %d, Net %u", phaseP,
            resultP->tlsStatus, resultP->tlsError, resultP->netError);
    else detailText[0] = '\0';
    FrmCustomAlert(RequestErrorAlert, errorText, detailText, "");
}

static void DeleteRadarFrames(AppState *stateP)
{
    UInt16 index;
    CanWeatherHttpCloseConnection(&stateP->weatherConnectionP);
    stateP->radarDisplayedImageP = 0;
    for (index = 0; index < RADAR_FRAME_COUNT; index++) {
        CanWeatherDeleteRadarImage(stateP->radarFrames[index]);
        stateP->radarFrames[index] = 0;
    }
    CanWeatherDeleteRadarImage(stateP->radarBaseMapP);
    stateP->radarBaseMapP = 0;
    stateP->radarTimelineReady = false;
    stateP->radarServerTimeKnown = false;
    stateP->radarLocalOffsetKnown = false;
    stateP->radarBaseMapAttempted = false;
    stateP->radarPrefetching = false;
    stateP->radarPlaying = false;
    stateP->radarFrame = RADAR_FRAME_COUNT - 1;
}

static void SetRadarTimelineLatest(AppState *stateP, UInt32 latest)
{
    UInt16 index;
    latest -= latest % RADAR_FRAME_SECONDS;
    /* Leave one publication interval for the newest GeoMet frame to arrive. */
    latest -= RADAR_FRAME_SECONDS;
    for (index = 0; index < RADAR_FRAME_COUNT; index++)
        stateP->radarFrameTimes[index] = latest -
            (RADAR_FRAME_COUNT - 1 - index) * RADAR_FRAME_SECONDS;
}

static UInt32 UtcNow(void)
{
    UInt32 now = TimGetSeconds();
    UInt32 romVersion = 0;
    FtrGet(sysFtrCreator, sysFtrNumROMVersion, &romVersion);
    if (romVersion >= sysMakeROMVersion(4, 0, 0, sysROMStageRelease, 0)) {
        Int16 timeZone = (Int16)PrefGetPreference(prefTimeZone);
        Int16 daylight =
            (Int16)PrefGetPreference(prefDaylightSavingAdjustment);
        now = TimTimeZoneToUTC(now, timeZone, daylight);
    }
    return now;
}

static void InitializeRadarTimeline(AppState *stateP)
{
    if (stateP->radarTimelineReady) return;
    SetRadarTimelineLatest(stateP, UtcNow());
    stateP->radarFrame = RADAR_FRAME_COUNT - 1;
    stateP->radarTimelineReady = true;
}

static void FinishWeatherRequest(AppState *stateP)
{
    CanWeatherHttpResult *resultP = &stateP->weatherResult;
    stateP->loading = false;
    if (resultP->status == canWeatherHttpCancelled) {
        CanWeatherHttpFree(resultP);
        RedrawActiveForm(stateP);
        return;
    }
    if (resultP->status != canWeatherHttpOk ||
        !CanWeatherParseUpdate(resultP->bodyP, resultP->bodyLength,
                               &stateP->weather)) {
        CanWeatherHttpResult errorResult = *resultP;
        if (resultP->status == canWeatherHttpOk) {
            errorResult.status = canWeatherHttpProtocol;
            errorResult.error = sysErrParamErr;
        }
        CanWeatherHttpFree(resultP);
        RedrawActiveForm(stateP);
        ShowRequestError(&errorResult);
        return;
    }
    CanWeatherHttpFree(resultP);
    stateP->forecastOffset = 0;
    RedrawActiveForm(stateP);
    if (stateP->view == canWeatherViewRadar &&
        stateP->radarFetchPending) {
        stateP->radarFetchPending = false;
        RequestRadarFrame(stateP, stateP->radarFrame, false);
    }
}

static void FinishRadarRequest(AppState *stateP)
{
    CanWeatherHttpResult *resultP = &stateP->weatherResult;
    Boolean wasPrefetching = stateP->radarPrefetching;
    UInt32 romVersion = 0;
    UInt16 drawScale = 1;
    if (resultP->status == canWeatherHttpCancelled) {
        stateP->loading = false;
        CanWeatherHttpFree(resultP);
        stateP->radarPrefetching = false;
        if (!wasPrefetching) RedrawRadarView(stateP);
        return;
    }
    if (resultP->serverTime != 0 && !stateP->radarServerTimeKnown) {
        Int32 localOffset = (Int32)(TimGetSeconds() - resultP->serverTime);
        SetRadarTimelineLatest(stateP, resultP->serverTime);
        stateP->radarServerTimeKnown = true;
        /* HTTP Date is UTC. Round out request latency to recover the offset
           represented by the Palm's visible local wall clock. */
        if (localOffset >= 0)
            localOffset = ((localOffset + 450L) / 900L) * 900L;
        else
            localOffset = -(((-localOffset + 450L) / 900L) * 900L);
        if (localOffset >= -24L * 60L * 60L &&
            localOffset <= 24L * 60L * 60L) {
            stateP->radarLocalOffsetSeconds = localOffset;
            stateP->radarLocalOffsetKnown = true;
        }
    }
    if (FtrGet(sysFtrCreator, sysFtrNumROMVersion, &romVersion) == errNone &&
        romVersion < sysMakeROMVersion(5, 0, 0, sysROMStageRelease, 0))
        drawScale = 2;
    if (resultP->status != canWeatherHttpOk ||
        !CanWeatherBeginRadarPngDecode((const UInt8 *)resultP->bodyP,
            resultP->bodyLength, drawScale, &stateP->radarDecodeJobP)) {
        CanWeatherHttpResult errorResult = *resultP;
        stateP->loading = false;
        if (!wasPrefetching) stateP->radarPlaying = false;
        if (resultP->status == canWeatherHttpOk) {
            errorResult.status = canWeatherHttpProtocol;
            errorResult.error = sysErrParamErr;
        }
        CanWeatherHttpFree(resultP);
        stateP->radarPrefetching = false;
        if (!wasPrefetching) {
            RedrawRadarView(stateP);
            ShowRequestError(&errorResult);
        }
        return;
    }
    stateP->radarDecodeKind = canWeatherRequestRadar;
}

static void FinishBaseMapRequest(AppState *stateP)
{
    CanWeatherHttpResult *resultP = &stateP->weatherResult;
    if (resultP->status == canWeatherHttpCancelled) {
        stateP->loading = false;
        CanWeatherHttpFree(resultP);
        RedrawRadarView(stateP);
        return;
    }
    if (resultP->status == canWeatherHttpOk &&
        CanWeatherBeginRadarPngDecode((const UInt8 *)resultP->bodyP,
            resultP->bodyLength, 1, &stateP->radarDecodeJobP)) {
        stateP->radarDecodeKind = canWeatherRequestBaseMap;
        return;
    }
    stateP->loading = false;
    CanWeatherHttpFree(resultP);
    /* The basemap is useful context but never blocks weather radar. */
    if (stateP->view == canWeatherViewRadar)
        QueueFetch(stateP, canWeatherRequestRadar);
}

static void AdvanceRadarDecode(AppState *stateP)
{
    CanWeatherRadarImage *imageP = 0;
    CanWeatherRadarImage *compositeP;
    Boolean wasPrefetching = stateP->radarPrefetching;
    UInt16 status = CanWeatherStepRadarPngDecode(
        &stateP->radarDecodeJobP, RADAR_DECODE_ROWS_PER_STEP, &imageP);
    if (status == canWeatherRadarDecodeRunning) return;
    stateP->loading = false;
    if (status == canWeatherRadarDecodeFailed) {
        CanWeatherHttpResult errorResult = stateP->weatherResult;
        Boolean showError = stateP->radarDecodeKind ==
            canWeatherRequestRadar &&
            !wasPrefetching;
        errorResult.status = canWeatherHttpProtocol;
        errorResult.error = sysErrParamErr;
        CanWeatherHttpFree(&stateP->weatherResult);
        stateP->radarPrefetching = false;
        if (stateP->radarDecodeKind == canWeatherRequestBaseMap) {
            if (stateP->view == canWeatherViewRadar)
                QueueFetch(stateP, canWeatherRequestRadar);
        } else if (showError) {
            stateP->radarPlaying = false;
            RedrawRadarView(stateP);
            ShowRequestError(&errorResult);
        }
        return;
    }
    CanWeatherHttpFree(&stateP->weatherResult);
    if (stateP->radarDecodeKind == canWeatherRequestBaseMap) {
        stateP->radarDisplayedImageP = 0;
        CanWeatherDeleteRadarImage(stateP->radarBaseMapP);
        stateP->radarBaseMapP = imageP;
        /* The queued radar request draws the map with the loading footer. */
        if (stateP->view == canWeatherViewRadar)
            QueueFetch(stateP, canWeatherRequestRadar);
        return;
    }
    compositeP = CanWeatherCompositeRadarImage(imageP,
        stateP->radarBaseMapP);
    if (compositeP != imageP) {
        CanWeatherDeleteRadarImage(imageP);
        imageP = compositeP;
    }
    if (stateP->radarDisplayedImageP ==
        stateP->radarFrames[stateP->radarFetchFrame])
        stateP->radarDisplayedImageP = 0;
    CanWeatherDeleteRadarImage(stateP->radarFrames[stateP->radarFetchFrame]);
    stateP->radarFrames[stateP->radarFetchFrame] = imageP;
    stateP->radarPrefetching = false;
    if (wasPrefetching) {
        StartNextRadarPrefetch(stateP);
        return;
    }
    stateP->radarFrame = stateP->radarFetchFrame;
    if (stateP->radarPlaying)
        stateP->radarNextFrameTick = TimGetTicks() +
            RADAR_PLAY_TICKS * SysTicksPerSecond();
    RedrawRadarView(stateP);
    StartNextRadarPrefetch(stateP);
}

static void CancelWeatherRequest(AppState *stateP)
{
    if (((stateP->weatherJobP != 0 || stateP->weatherFetchEventQueued) &&
         stateP->requestKind == canWeatherRequestBaseMap) ||
        (stateP->radarDecodeJobP != 0 &&
         stateP->radarDecodeKind == canWeatherRequestBaseMap))
        stateP->radarBaseMapAttempted = false;
    if (stateP->weatherJobP != 0)
        CanWeatherHttpCancel(&stateP->weatherJobP);
    CanWeatherCancelRadarPngDecode(&stateP->radarDecodeJobP);
    CanWeatherHttpFree(&stateP->weatherResult);
    stateP->loading = false;
    stateP->weatherFetchEventQueued = false;
    stateP->radarPrefetching = false;
}

static void FormatHundredths(Char *targetP, Int16 value)
{
    UInt16 magnitude = value < 0 ? (UInt16)-value : (UInt16)value;
    StrPrintF(targetP, "%s%u.%02u", value < 0 ? "-" : "",
              magnitude / 100, magnitude % 100);
}

static void BuildRadarUrl(AppState *stateP, Char *urlP, Coord width,
                          Coord height, UInt32 frameTime)
{
    Char south[16], west[16], north[16], east[16];
    Char time[28];
    DateTimeType dateTime;
    FormatHundredths(south, stateP->weather.latitudeHundredths - 150);
    FormatHundredths(north, stateP->weather.latitudeHundredths + 150);
    FormatHundredths(west, stateP->weather.longitudeHundredths - 210);
    FormatHundredths(east, stateP->weather.longitudeHundredths + 210);
    TimSecondsToDateTime(frameTime, &dateTime);
    StrPrintF(time, "%04u-%02u-%02uT%02u:%02u:%02uZ", dateTime.year,
        dateTime.month, dateTime.day, dateTime.hour, dateTime.minute,
        dateTime.second);
    if (stateP->radarServerTimeKnown)
        StrPrintF(urlP, "https://geo.weather.gc.ca/geomet?SERVICE=WMS&"
            "VERSION=1.3.0&REQUEST=GetMap&LAYERS=RADAR_1KM_RRAI&STYLES=&"
            "CRS=EPSG:4326&BBOX=%s,%s,%s,%s&WIDTH=%u&HEIGHT=%u&"
            "FORMAT=image/png&TRANSPARENT=TRUE&TIME=%s",
            south, west, north, east, width, height, time);
    else
        StrPrintF(urlP, "https://geo.weather.gc.ca/geomet?SERVICE=WMS&"
            "VERSION=1.3.0&REQUEST=GetMap&LAYERS=RADAR_1KM_RRAI&STYLES=&"
            "CRS=EPSG:4326&BBOX=%s,%s,%s,%s&WIDTH=%u&HEIGHT=%u&"
            "FORMAT=image/png&TRANSPARENT=TRUE",
            south, west, north, east, width, height);
}

static void BuildBaseMapUrl(AppState *stateP, Char *urlP, Coord width,
                            Coord height)
{
    Char south[16], west[16], north[16], east[16];
    FormatHundredths(south, stateP->weather.latitudeHundredths - 150);
    FormatHundredths(north, stateP->weather.latitudeHundredths + 150);
    FormatHundredths(west, stateP->weather.longitudeHundredths - 210);
    FormatHundredths(east, stateP->weather.longitudeHundredths + 210);
    StrPrintF(urlP, BASEMAP_URL_PREFIX "?SERVICE=WMS&VERSION=1.3.0&"
        "REQUEST=GetMap&LAYERS=CBMT&STYLES=&CRS=EPSG:4326&"
        "BBOX=%s,%s,%s,%s&WIDTH=%u&HEIGHT=%u&FORMAT=image/png&"
        "TRANSPARENT=FALSE", south, west, north, east, width, height);
}

static void AdvanceWeatherRequest(AppState *stateP)
{
    if (stateP->weatherJobP == 0) {
        Char url[384];
        UInt32 bodyCapacity = WEATHER_BODY_CAPACITY;
        if (!stateP->radarPrefetching) {
            stateP->loading = true;
            if (stateP->requestKind == canWeatherRequestRadar ||
                stateP->requestKind == canWeatherRequestBaseMap)
                RedrawRadarView(stateP);
            else
                RedrawActiveForm(stateP);
        }
        if (stateP->requestKind == canWeatherRequestRadar ||
            stateP->requestKind == canWeatherRequestBaseMap) {
            FormType *formP = FrmGetActiveForm();
            UInt16 gadgetIndex = FrmGetObjectIndex(formP, RadarGadget);
            RectangleType bounds;
            Coord width;
            Coord height;
            UInt32 romVersion = 0;
            Boolean legacyRadar = false;
            FrmGetObjectBounds(formP, gadgetIndex, &bounds);
            width = bounds.extent.x;
            height = CanWeatherRadarMapHeight(&bounds, stateP->weather.city);
            if (stateP->requestKind == canWeatherRequestRadar &&
                FtrGet(sysFtrCreator, sysFtrNumROMVersion, &romVersion) ==
                    errNone && romVersion < sysMakeROMVersion(5, 0, 0,
                    sysROMStageRelease, 0))
                legacyRadar = true;
            /* Fit the live viewport to the decoder's memory budget without
               assuming a particular screen size or aspect ratio. */
            CanWeatherConstrainRadarDimensions(&width, &height);
            if (legacyRadar) {
                width = (width + 1) / 2;
                height = height / 2;
            }
            if (stateP->requestKind == canWeatherRequestBaseMap)
                BuildBaseMapUrl(stateP, url, width, height);
            else
                BuildRadarUrl(stateP, url, width, height,
                    stateP->radarFrameTimes[stateP->radarFetchFrame]);
            bodyCapacity = RADAR_BODY_CAPACITY;
        } else {
            StrPrintF(url, "%s%s?f=json", WEATHER_URL_PREFIX,
                      stateP->cityId);
        }
        if (!CanWeatherHttpStart(stateP->tlsRefNum, stateP->tlsProtocol,
                url, bodyCapacity,
                stateP->requestKind == canWeatherRequestRadar,
                &stateP->weatherConnectionP,
                &stateP->weatherResult, &stateP->weatherJobP)) {
            if (stateP->requestKind == canWeatherRequestRadar)
                FinishRadarRequest(stateP);
            else if (stateP->requestKind == canWeatherRequestBaseMap)
                FinishBaseMapRequest(stateP);
            else FinishWeatherRequest(stateP);
            return;
        }
    } else if (CanWeatherHttpStep(&stateP->weatherJobP) ==
               canWeatherHttpFinished) {
        if (stateP->requestKind == canWeatherRequestRadar)
            FinishRadarRequest(stateP);
        else if (stateP->requestKind == canWeatherRequestBaseMap)
            FinishBaseMapRequest(stateP);
        else FinishWeatherRequest(stateP);
        return;
    }
    QueueFetch(stateP, stateP->requestKind);
}

static void QueueFetch(AppState *stateP, CanWeatherRequestKind kind)
{
    if (stateP->weatherFetchEventQueued) return;
    if (stateP->weatherJobP == 0) stateP->requestKind = kind;
    /* EventLoop wakes on a short timeout while this flag is set.  Avoid a
       self-replenishing custom-event stream, which can get ahead of pen and
       menu input while a background radar prefetch is active. */
    stateP->weatherFetchEventQueued = true;
}

static Boolean RequestInProgress(const AppState *stateP)
{
    return stateP->weatherFetchEventQueued || stateP->weatherJobP != 0 ||
        stateP->radarDecodeJobP != 0;
}

static void StartNextRadarPrefetch(AppState *stateP)
{
    UInt16 frame = stateP->radarFrame;
    UInt16 remaining = RADAR_FRAME_COUNT;
    /* Without a server timestamp all requests would return the latest
       image, regardless of the requested frame. */
    if (stateP->view != canWeatherViewRadar || !stateP->radarServerTimeKnown) {
        CanWeatherHttpCloseConnection(&stateP->weatherConnectionP);
        return;
    }
    if (RequestInProgress(stateP)) return;
    /* Fetch in playback order, including after a slider jump. Keep only
       one request in flight, even while cached frames are playing. */
    while (remaining-- != 0) {
        if (++frame == RADAR_FRAME_COUNT) frame = 0;
        if (stateP->radarFrames[frame] == 0) {
            stateP->radarFetchFrame = frame;
            stateP->radarPrefetching = true;
            QueueFetch(stateP, canWeatherRequestRadar);
            return;
        }
    }
    CanWeatherHttpCloseConnection(&stateP->weatherConnectionP);
}

static void RequestRadarFrame(AppState *stateP, UInt16 frame,
                              Boolean refresh)
{
    Boolean cached;
    if (RequestInProgress(stateP) &&
        stateP->requestKind == canWeatherRequestWeather) {
        stateP->radarFetchPending = true;
        return;
    }
    InitializeRadarTimeline(stateP);
    if (!stateP->radarServerTimeKnown) frame = RADAR_FRAME_COUNT - 1;
    if (frame >= RADAR_FRAME_COUNT) frame = RADAR_FRAME_COUNT - 1;
    stateP->radarFrame = frame;
    cached = !refresh && stateP->radarFrames[frame] != 0;
    if (!refresh && stateP->radarPrefetching &&
        stateP->radarFetchFrame == frame) {
        /* Play or a slider tap can catch the next frame mid-download or
           mid-decode. Finish that work as the visible request. */
        stateP->radarPrefetching = false;
        stateP->loading = true;
        RedrawRadarView(stateP);
        return;
    }
    if (RequestInProgress(stateP) && !(cached && stateP->radarPrefetching))
        CancelWeatherRequest(stateP);
    if (cached) {
        RedrawRadarView(stateP);
        StartNextRadarPrefetch(stateP);
        return;
    }
    stateP->radarFetchFrame = frame;
    if (stateP->radarBaseMapP == 0 &&
        !stateP->radarBaseMapAttempted) {
        stateP->radarBaseMapAttempted = true;
        QueueFetch(stateP, canWeatherRequestBaseMap);
        return;
    }
    QueueFetch(stateP, canWeatherRequestRadar);
}

static void SetObjectVisible(FormType *formP, UInt16 id, Boolean visible)
{
    UInt16 index = FrmGetObjectIndex(formP, id);
    if (visible) FrmShowObject(formP, index);
    else FrmHideObject(formP, index);
}

static void SetGraffitiIndicatorVisible(FormType *formP, Boolean visible)
{
    UInt16 index;
    UInt16 count = FrmGetNumberOfObjects(formP);
    for (index = 0; index < count; index++) {
        if (FrmGetObjectType(formP, index) == frmGraffitiStateObj) {
            if (visible) FrmShowObject(formP, index);
            else FrmHideObject(formP, index);
            return;
        }
    }
}

static void SetViewVisible(FormType *formP, CanWeatherView view,
                           Boolean visible)
{
    if (view == canWeatherViewCurrent) {
        SetObjectVisible(formP, CurrentGadget, visible);
        SetObjectVisible(formP, CurrentDetailsButton, visible);
    } else if (view == canWeatherViewRadar) {
        SetObjectVisible(formP, RadarGadget, visible);
        SetObjectVisible(formP, RadarTimeSlider, visible);
        SetObjectVisible(formP, RadarPlayButton, visible);
    } else if (view == canWeatherViewForecast) {
        SetObjectVisible(formP, ForecastGadget, visible);
        SetObjectVisible(formP, ForecastScrollBar, visible);
    } else if (view == canWeatherViewCity) {
        if (!visible) FrmSetFocus(formP, noFocus);
        SetObjectVisible(formP, CitySearchLabel, visible);
        SetObjectVisible(formP, CitySearchField, visible);
        SetObjectVisible(formP, CitySearchButton, visible);
        SetObjectVisible(formP, CityStatusLabel, visible);
        SetObjectVisible(formP, CityResultsList, visible);
        SetObjectVisible(formP, CitySelectionGadget, visible);
        SetObjectVisible(formP, CityUseButton, visible);
        SetGraffitiIndicatorVisible(formP, visible);
    }
}

static void AppendDetailLine(Char *targetP, UInt16 capacity,
                             const Char *lineP)
{
    UInt16 used = StrLen(targetP);
    UInt16 length = StrLen(lineP);
    if (used >= capacity - 1) return;
    if (length > capacity - used - 1) length = capacity - used - 1;
    MemMove(targetP + used, lineP, length);
    targetP[used + length] = '\0';
}

static void FormatTenths(Char *targetP, Int16 value)
{
    UInt16 magnitude = value < 0 ? (UInt16)-value : (UInt16)value;
    StrPrintF(targetP, "%s%u.%u", value < 0 ? "-" : "",
              magnitude / 10, magnitude % 10);
}

static Boolean WeatherTextHandleEvent(EventType *eventP)
{
    FormType *formP = FrmGetActiveForm();
    FieldType *fieldP = FrmGetObjectPtr(formP,
        FrmGetObjectIndex(formP, WeatherTextField));
    ScrollBarType *scrollP = FrmGetObjectPtr(formP,
        FrmGetObjectIndex(formP, WeatherTextScrollBar));
    UInt16 position, textHeight, fieldHeight;
    Int16 delta;
    FldGetScrollValues(fieldP, &position, &textHeight, &fieldHeight);
    if (eventP->eType == sclRepeatEvent &&
        eventP->data.sclRepeat.scrollBarID == WeatherTextScrollBar) {
        delta = eventP->data.sclRepeat.newValue - position;
    } else if (eventP->eType == sclExitEvent &&
        eventP->data.sclExit.scrollBarID == WeatherTextScrollBar) {
        delta = eventP->data.sclExit.newValue - position;
    } else if (eventP->eType == keyDownEvent &&
        (eventP->data.keyDown.chr == chrPageUp ||
         eventP->data.keyDown.chr == chrPageDown)) {
        delta = fieldHeight > 1 ? fieldHeight - 1 : 1;
        if (eventP->data.keyDown.chr == chrPageUp) delta = -delta;
    } else {
        return false;
    }
    if (delta != 0)
        FldScrollField(fieldP, delta > 0 ? delta : -delta,
                       delta > 0 ? winDown : winUp);
    FldGetScrollValues(fieldP, &position, &textHeight, &fieldHeight);
    SclSetScrollBar(scrollP, position, 0,
        textHeight > fieldHeight ? textHeight - fieldHeight : 0,
        fieldHeight > 1 ? fieldHeight - 1 : 1);
    return true;
}

static void ShowWeatherText(Char *titleP, Char *textP)
{
    FormType *formP = FrmInitForm(WeatherTextForm);
    FieldType *fieldP;
    ScrollBarType *scrollP;
    UInt16 position, textHeight, fieldHeight;
    if (formP == 0) return;
    fieldP = FrmGetObjectPtr(formP, FrmGetObjectIndex(formP, WeatherTextField));
    scrollP = FrmGetObjectPtr(formP,
        FrmGetObjectIndex(formP, WeatherTextScrollBar));
    FrmSetTitle(formP, titleP);
    FldSetTextPtr(fieldP, textP);
    FldRecalculateField(fieldP, false);
    FldGetScrollValues(fieldP, &position, &textHeight, &fieldHeight);
    SclSetScrollBar(scrollP, position, 0,
        textHeight > fieldHeight ? textHeight - fieldHeight : 0,
        fieldHeight > 1 ? fieldHeight - 1 : 1);
    FrmSetEventHandler(formP, WeatherTextHandleEvent);
    FrmDoDialog(formP);
    FldSetTextPtr(fieldP, 0);
    FrmDeleteForm(formP);
}

static void ShowWeatherDetails(const CanWeatherData *weatherP)
{
    Char details[sizeof(weatherP->city) + sizeof(weatherP->condition) +
                 sizeof(weatherP->alert) + sizeof(weatherP->station) + 160];
    Char line[96];
    Char value[16];
    StrPrintF(details, "%s\n%s\n\n", weatherP->city, weatherP->condition);
    if (weatherP->alert[0] != '\0') {
        AppendDetailLine(details, sizeof(details), weatherP->alert);
        AppendDetailLine(details, sizeof(details), "\n\n");
    }
    StrPrintF(line, "Humidity: %d%%\nWind: %s %d km/h\n",
              weatherP->humidity, weatherP->windDirection,
              weatherP->windSpeed);
    AppendDetailLine(details, sizeof(details), line);
    if (weatherP->hasWindGust) {
        StrPrintF(line, "Wind gust: %d km/h\n", weatherP->windGust);
        AppendDetailLine(details, sizeof(details), line);
    }
    if (weatherP->hasWindBearing) {
        StrPrintF(line, "Wind bearing: %d\260\n", weatherP->windBearing);
        AppendDetailLine(details, sizeof(details), line);
    }
    if (weatherP->hasDewPoint) {
        FormatTenths(value, weatherP->dewPointTenths);
        StrPrintF(line, "Dew point: %s\260C\n", value);
        AppendDetailLine(details, sizeof(details), line);
    }
    if (weatherP->hasPressure) {
        FormatTenths(value, weatherP->pressureTenths);
        if (weatherP->pressureTendency[0] != '\0')
            StrPrintF(line, "Pressure: %s kPa (%s)\n", value,
                      weatherP->pressureTendency);
        else
            StrPrintF(line, "Pressure: %s kPa\n", value);
        AppendDetailLine(details, sizeof(details), line);
    }
    if (weatherP->station[0] != '\0') {
        StrPrintF(line, "Station: %s", weatherP->station);
        AppendDetailLine(details, sizeof(details), line);
    }
    ShowWeatherText("Weather Details", details);
}

static void InitializeCityView(AppState *stateP)
{
    FormType *formP = FrmGetActiveForm();
    UInt16 fieldIndex = FrmGetObjectIndex(formP, CitySearchField);
    UInt16 listIndex = FrmGetObjectIndex(formP, CityResultsList);
    FieldType *fieldP = (FieldType *)FrmGetObjectPtr(formP, fieldIndex);
    ListType *listP = (ListType *)FrmGetObjectPtr(formP, listIndex);
    if (FldGetTextHandle(fieldP) == 0) {
        MemHandle fieldH = MemHandleNew(32);
        if (fieldH != 0) {
            Char *textP = (Char *)MemHandleLock(fieldH);
            textP[0] = '\0';
            MemHandleUnlock(fieldH);
            FldSetTextHandle(fieldP, fieldH);
        }
    }
    stateP->cityResultCount = 0;
    LstSetDrawFunction(listP, CanWeatherDrawCityChoice);
    LstSetListChoices(listP, 0, 0);
    CanWeatherSetCityStatus("Enter at least 2 characters");
}

static void OpenActiveForm(AppState *stateP)
{
    FormType *formP = FrmGetActiveForm();
    GetUsableDisplayExtent(&stateP->formWidth, &stateP->formHeight);
    LayoutForm(stateP);
    ConfigureGadget(stateP);
    InitializeCityView(stateP);
    SetViewVisible(formP, canWeatherViewForecast, false);
    SetViewVisible(formP, canWeatherViewRadar, false);
    SetViewVisible(formP, canWeatherViewCity, false);
    SetViewVisible(formP, canWeatherViewCurrent, true);
    FrmDrawForm(formP);
    if (stateP->fetchPending && stateP->view == canWeatherViewCurrent) {
        stateP->fetchPending = false;
        QueueFetch(stateP, canWeatherRequestWeather);
    }
}

static Err PrepareForms(void)
{
    FormType *formP = FrmInitForm(MainForm);
    if (formP == 0) return memErrNotEnoughSpace;
    ConfigureDynamicInputArea(formP);
    return errNone;
}

static void SwitchView(AppState *stateP, CanWeatherView view)
{
    FormType *formP = FrmGetActiveForm();
    Char *titleP;
    if (view == stateP->view) return;
    if (stateP->view == canWeatherViewRadar) {
        stateP->radarPlaying = false;
        stateP->radarDisplayedImageP = 0;
        if (RequestInProgress(stateP) &&
            stateP->requestKind != canWeatherRequestWeather)
            CancelWeatherRequest(stateP);
        CanWeatherHttpCloseConnection(&stateP->weatherConnectionP);
    }
    RestoreTrackedOrientation(stateP);
    stateP->forecastPressedP = 0;
    SetViewVisible(formP, stateP->view, false);
    stateP->view = view;
    titleP = view == canWeatherViewForecast ? "Weekly Forecast" :
        (view == canWeatherViewRadar ? "Radar" :
        (view == canWeatherViewCity ? "Select City" : "CanWeather"));
    FrmSetTitle(formP, titleP);
    /* Menus can temporarily change the display extent on Palm OS 5. */
    LayoutForm(stateP);
    if (view == canWeatherViewCity) InitializeCityView(stateP);
    if (view == canWeatherViewForecast)
        CanWeatherUpdateForecastScrollBar(&stateP->weather,
                                          &stateP->forecastOffset);
    if (view == canWeatherViewRadar) {
        InitializeRadarTimeline(stateP);
        UpdateRadarControls(stateP);
    }
    SetViewVisible(formP, view, true);
    FrmDrawForm(formP);
    if (view == canWeatherViewCity)
        FrmSetFocus(formP, FrmGetObjectIndex(formP, CitySearchField));
    if (stateP->fetchPending && view == canWeatherViewCurrent) {
        stateP->fetchPending = false;
        QueueFetch(stateP, canWeatherRequestWeather);
    }
    if (view == canWeatherViewRadar &&
        stateP->radarFrames[stateP->radarFrame] == 0) {
        if (RequestInProgress(stateP))
            stateP->radarFetchPending = true;
        else if (stateP->weather.latitudeHundredths != 0 ||
                 stateP->weather.longitudeHundredths != 0)
            RequestRadarFrame(stateP, stateP->radarFrame, false);
    } else if (view == canWeatherViewRadar)
        StartNextRadarPrefetch(stateP);
}

static void SetRadarPlaying(AppState *stateP, Boolean playing)
{
    if (playing && !stateP->radarServerTimeKnown) return;
    stateP->radarPlaying = playing;
    stateP->radarNextFrameTick = TimGetTicks();
    RedrawRadarView(stateP);
    if (!playing) StartNextRadarPrefetch(stateP);
}

static void AdvanceRadarPlayback(AppState *stateP)
{
    UInt16 nextFrame;
    if (!stateP->radarPlaying || stateP->view != canWeatherViewRadar ||
        (!stateP->radarPrefetching && RequestInProgress(stateP)) ||
        (Int32)(TimGetTicks() - stateP->radarNextFrameTick) < 0)
        return;
    nextFrame = stateP->radarFrame + 1;
    if (nextFrame >= RADAR_FRAME_COUNT) nextFrame = 0;
    RequestRadarFrame(stateP, nextFrame, false);
    if (stateP->radarFrames[nextFrame] != 0)
        stateP->radarNextFrameTick = TimGetTicks() +
            RADAR_PLAY_TICKS * SysTicksPerSecond();
}

static Boolean HandleEvent(EventType *eventP, AppState *stateP)
{
    FormType *formP;
    if ((UInt16)eventP->eType == winDisplayChangedEvent) {
        FormType *activeFormP = FrmGetActiveForm();
        UInt16 radarIndex = FrmGetObjectIndex(activeFormP, RadarGadget);
        Coord oldRadarWidth = 0;
        Coord oldRadarHeight = 0;
        Coord newRadarWidth = 0;
        Coord newRadarHeight = 0;
        Boolean radarSizeChanged = false;
        RectangleType radarBounds;
        /* Menu presentation can produce a transient resize notification on
           some devices. Defer it until the menu is gone so a real rotation
           is never lost and temporary menu geometry is never laid out. */
        if (stateP->menuActive || MenuGetActiveMenu() != 0) {
            stateP->displayChangePending = true;
            return true;
        }
        if (SupportsOrientation())
            stateP->orientation = SysGetOrientation();
        if (stateP->view == canWeatherViewRadar) {
            FrmGetObjectBounds(activeFormP, radarIndex, &radarBounds);
            oldRadarWidth = radarBounds.extent.x;
            oldRadarHeight = radarBounds.extent.y;
        }
        GetUsableDisplayExtent(&stateP->formWidth, &stateP->formHeight);
        LayoutForm(stateP);
        if (stateP->view == canWeatherViewRadar) {
            FrmGetObjectBounds(activeFormP, radarIndex, &radarBounds);
            newRadarWidth = radarBounds.extent.x;
            newRadarHeight = radarBounds.extent.y;
            radarSizeChanged = oldRadarWidth != newRadarWidth ||
                oldRadarHeight != newRadarHeight;
            if (radarSizeChanged) {
                CancelWeatherRequest(stateP);
                DeleteRadarFrames(stateP);
            }
        }
        ConfigureGadget(stateP);
        if (stateP->view == canWeatherViewForecast)
            CanWeatherUpdateForecastScrollBar(&stateP->weather,
                                              &stateP->forecastOffset);
        FrmDrawForm(activeFormP);
        if (stateP->view == canWeatherViewRadar) {
            UpdateRadarControls(stateP);
            if (radarSizeChanged)
                RequestRadarFrame(stateP, RADAR_FRAME_COUNT - 1, false);
        }
        return true;
    }
    switch ((UInt16)eventP->eType) {
        case frmLoadEvent:
            formP = FrmInitForm(eventP->data.frmLoad.formID);
            ConfigureDynamicInputArea(formP);
            FrmSetActiveForm(formP);
            return true;
        case frmOpenEvent:
            OpenActiveForm(stateP);
            return true;
        case winEnterEvent:
            if (HasDynamicInputArea())
                PINSetInputTriggerState(pinInputTriggerEnabled);
            if (SupportsOrientation())
                SysSetOrientationTriggerState(sysOrientationTriggerEnabled);
            break;
        case penDownEvent:
            if (stateP->view == canWeatherViewForecast)
                stateP->forecastPressedP = CanWeatherForecastAtPoint(
                    &stateP->weather, stateP->forecastOffset,
                    eventP->screenX, eventP->screenY);
            break;
        case penUpEvent:
            if (stateP->view == canWeatherViewForecast &&
                stateP->forecastPressedP != 0) {
                const CanWeatherPeriod *periodP = CanWeatherForecastAtPoint(
                    &stateP->weather, stateP->forecastOffset,
                    eventP->screenX, eventP->screenY);
                Boolean activate = periodP == stateP->forecastPressedP;
                stateP->forecastPressedP = 0;
                if (activate) {
                    Char details[sizeof(periodP->name) +
                                 sizeof(periodP->summary) + 24];
                    StrPrintF(details, "%s\n%s %d\260C\n\n%s", periodP->name,
                        periodP->isHigh ? "High" : "Low",
                        periodP->temperature, periodP->summary);
                    ShowWeatherText("Forecast Details", details);
                    return true;
                }
            }
            break;
        case ctlSelectEvent:
            if (eventP->data.ctlSelect.controlID ==
                CurrentDetailsButton) {
                ShowWeatherDetails(&stateP->weather);
                return true;
            }
            if (eventP->data.ctlSelect.controlID == CitySearchButton) {
                CanWeatherSearchCities(stateP);
                return true;
            }
            if (eventP->data.ctlSelect.controlID == CityUseButton) {
                if (CanWeatherUseSelectedCity(stateP)) {
                    CancelWeatherRequest(stateP);
                    DeleteRadarFrames(stateP);
                    stateP->radarFetchPending = false;
                    stateP->fetchPending = true;
                    SwitchView(stateP, canWeatherViewCurrent);
                }
                return true;
            }
            if (eventP->data.ctlSelect.controlID == RadarPlayButton) {
                SetRadarPlaying(stateP, !stateP->radarPlaying);
                return true;
            }
            if (eventP->data.ctlSelect.controlID == RadarTimeSlider) {
                stateP->radarPlaying = false;
                RequestRadarFrame(stateP,
                    eventP->data.ctlSelect.value, false);
                return true;
            }
            break;
        case lstSelectEvent:
            if (eventP->data.lstSelect.listID == CityResultsList) {
                CanWeatherRedrawCitySelection(stateP);
                return true;
            }
            break;
        case menuEvent:
            if (eventP->data.menu.itemID == CurrentMenuItem) {
                SwitchView(stateP, canWeatherViewCurrent);
                return true;
            }
            if (eventP->data.menu.itemID == WeeklyMenuItem) {
                SwitchView(stateP, canWeatherViewForecast);
                return true;
            }
            if (eventP->data.menu.itemID == RadarMenuItem) {
                SwitchView(stateP, canWeatherViewRadar);
                return true;
            }
            if (eventP->data.menu.itemID == SelectCityMenuItem) {
                SwitchView(stateP, canWeatherViewCity);
                return true;
            }
            if (eventP->data.menu.itemID == RefreshMenuItem) {
                CancelWeatherRequest(stateP);
                if (stateP->view == canWeatherViewRadar)
                    RequestRadarFrame(stateP, stateP->radarFrame, true);
                else if (stateP->view == canWeatherViewCurrent)
                    QueueFetch(stateP, canWeatherRequestWeather);
                else {
                    stateP->fetchPending = true;
                    SwitchView(stateP, canWeatherViewCurrent);
                }
                return true;
            }
            if (eventP->data.menu.itemID == AboutMenuItem) {
                FrmCustomAlert(AboutAlert, APP_VERSION, "", "");
                return true;
            }
            if (eventP->data.menu.itemID == NoticesMenuItem) {
                FrmAlert(NoticesAlert);
                return true;
            }
            break;
        case sclRepeatEvent:
            if (eventP->data.sclRepeat.scrollBarID == ForecastScrollBar) {
                CanWeatherScrollForecastTo(&stateP->weather,
                    &stateP->forecastOffset,
                    eventP->data.sclRepeat.newValue);
                return true;
            }
            break;
        case sclExitEvent:
            if (eventP->data.sclRepeat.scrollBarID == ForecastScrollBar) {
                CanWeatherScrollForecastTo(&stateP->weather,
                    &stateP->forecastOffset,
                    eventP->data.sclRepeat.newValue);
                return true;
            }
            break;
        case nilEvent:
            if (stateP->radarDecodeJobP != 0)
                AdvanceRadarDecode(stateP);
            if (stateP->weatherFetchEventQueued) {
                stateP->weatherFetchEventQueued = false;
                AdvanceWeatherRequest(stateP);
            }
            AdvanceRadarPlayback(stateP);
            return stateP->radarPlaying ||
                stateP->weatherFetchEventQueued ||
                stateP->radarDecodeJobP != 0;
        case keyDownEvent:
            if (stateP->view == canWeatherViewCity &&
                (eventP->data.keyDown.chr == linefeedChr ||
                 eventP->data.keyDown.chr == chrCarriageReturn)) {
                CanWeatherSearchCities(stateP);
                return true;
            }
            if (stateP->view == canWeatherViewForecast &&
                (eventP->data.keyDown.chr == chrPageDown ||
                eventP->data.keyDown.chr == chrDownArrow)) {
                CanWeatherScrollForecastTo(&stateP->weather,
                    &stateP->forecastOffset, stateP->forecastOffset + 1);
                return true;
            }
            if (stateP->view == canWeatherViewForecast &&
                (eventP->data.keyDown.chr == chrPageUp ||
                eventP->data.keyDown.chr == chrUpArrow)) {
                CanWeatherScrollForecastTo(&stateP->weather,
                    &stateP->forecastOffset,
                    (Int16)stateP->forecastOffset - 1);
                return true;
            }
            break;
        default:
            break;
    }
    return false;
}

static void EventLoop(AppState *stateP)
{
    EventType event;
    UInt16 error;
    Int32 waitTicks;
    do {
        /* Poll input between bounded decode steps without sleeping a tick
           per eight rows. Cached playback sleeps until the next frame. */
        if (stateP->radarDecodeJobP != 0)
            waitTicks = evtNoWait;
        else if (stateP->weatherFetchEventQueued)
            waitTicks = 1;
        else if (stateP->radarPlaying) {
            waitTicks = (Int32)(stateP->radarNextFrameTick - TimGetTicks());
            if (waitTicks < 0) waitTicks = evtNoWait;
        } else
            waitTicks = evtWaitForever;
        EvtGetEvent(&event, waitTicks);
        if (event.eType == keyDownEvent &&
            event.data.keyDown.chr == menuChr) {
            stateP->menuActive = true;
        }
        if (!SysHandleEvent(&event) && !MenuHandleEvent(0, &event, &error) &&
            !HandleEvent(&event, stateP)) FrmDispatchEvent(&event);
        if (MenuGetActiveMenu() != 0) {
            stateP->menuActive = true;
        } else if (stateP->menuActive && event.eType != keyDownEvent) {
            stateP->menuActive = false;
            if (stateP->displayChangePending) {
                EventType displayEvent;
                stateP->displayChangePending = false;
                MemSet(&displayEvent, sizeof(displayEvent), 0);
                displayEvent.eType = winDisplayChangedEvent;
                EvtAddUniqueEventToQueue(&displayEvent, 0, true);
            }
        }
    } while (event.eType != appStopEvent);
}

UInt32 PilotMain(UInt16 cmd, void *cmdPBP, UInt16 launchFlags)
{
    AppState *stateP;
    UInt32 romVersion;
    Err error;
    Char errorText[16];
    (void)cmdPBP;
    (void)launchFlags;
    if (cmd != sysAppLaunchCmdNormalLaunch) return errNone;
    FtrGet(sysFtrCreator, sysFtrNumROMVersion, &romVersion);
    if (romVersion < sysMakeROMVersion(MIN_OS_MAJOR, MIN_OS_MINOR, 0,
                                       sysROMStageRelease, 0)) {
        FrmAlert(RomIncompatibleAlert);
        return sysErrRomIncompatible;
    }
    stateP = (AppState *)MemPtrNew(sizeof(*stateP));
    if (stateP == 0) return memErrNotEnoughSpace;
    MemSet(stateP, sizeof(*stateP), 0);
    stateP->view = canWeatherViewCurrent;
    EnableOrientationSupport(stateP);
    CanWeatherLoadCityPreference(stateP);
    stateP->fetchPending = true;
    error = OpenLibraries(stateP);
    if (error != errNone) {
        StrPrintF(errorText, "%u", (UInt16)error);
        FrmCustomAlert(LibraryMissingAlert, errorText, "", "");
        CloseLibraries(stateP);
        RestoreOrientationSupport(stateP);
        MemPtrFree(stateP);
        return error;
    }
    error = PrepareForms();
    if (error != errNone) {
        FrmCloseAllForms();
        CloseLibraries(stateP);
        RestoreOrientationSupport(stateP);
        MemPtrFree(stateP);
        return error;
    }
    RegisterResizeNotification(stateP);
    {
        FormType *formP = FrmGetFormPtr(MainForm);
        FrmSetActiveForm(formP);
    }
    OpenActiveForm(stateP);
    EventLoop(stateP);
    CancelWeatherRequest(stateP);
    DeleteRadarFrames(stateP);
    UnregisterResizeNotification(stateP);
    FrmCloseAllForms();
    CloseLibraries(stateP);
    RestoreOrientationSupport(stateP);
    MemPtrFree(stateP);
    return errNone;
}
