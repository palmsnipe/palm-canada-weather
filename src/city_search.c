#include <PalmOS.h>

#include "city_search.h"
#include "resource.h"

#define APP_CREATOR 'CanW'
#define CITY_PREF_VERSION 1
#define DEFAULT_CITY_ID "on-118"

static UInt8 FoldAscii(UInt8 value)
{
    return value >= 'A' && value <= 'Z' ? (UInt8)(value + ('a' - 'A')) :
        value;
}

static Boolean ContainsCaseless(const UInt8 *textP, UInt16 textLength,
                                const UInt8 *queryP, UInt16 queryLength)
{
    const UInt8 *lastP;
    UInt8 first;
    if (queryLength > textLength) return false;
    first = queryP[0];
    lastP = textP + textLength - queryLength;
    for (; textP <= lastP; textP++) {
        UInt16 index = 1;
        if (FoldAscii(*textP) != first) continue;
        while (index < queryLength &&
            FoldAscii(textP[index]) == queryP[index]) index++;
        if (index == queryLength) return true;
    }
    return false;
}

void CanWeatherSetCityStatus(const Char *textP)
{
    FormType *formP = FrmGetActiveForm();
    FrmCopyLabel(formP, CityStatusLabel, textP);
}

void CanWeatherDrawCityChoice(Int16 item, RectangleType *boundsP,
                             Char **choicesPP)
{
    const Char *labelP = choicesPP[item];
    WinDrawTruncChars(labelP, (Int16)StrLen(labelP), boundsP->topLeft.x + 1,
        boundsP->topLeft.y, boundsP->extent.x - 3);
}

void CanWeatherDrawCitySelection(const AppState *stateP,
                                  const RectangleType *boundsP)
{
    FormType *formP = FrmGetActiveForm();
    ListType *listP = FrmGetObjectPtr(formP,
        FrmGetObjectIndex(formP, CityResultsList));
    Int16 selection = LstGetSelection(listP);
    const Char *labelP;
    UInt16 firstLength;
    Coord width = boundsP->extent.x - 4;
    Coord x = boundsP->topLeft.x + 2;
    Coord y = boundsP->topLeft.y;
    FontID previousFont;
    WinEraseRectangle(boundsP, 0);
    if (selection < 0 || (UInt16)selection >= stateP->cityResultCount) return;
    labelP = stateP->cityResultLabels[selection];
    previousFont = FntSetFont(stdFont);
    firstLength = FntWordWrap(labelP, width);
    WinDrawTruncChars(labelP, firstLength, x, y, width);
    labelP += firstLength;
    while (*labelP == ' ') labelP++;
    if (*labelP != '\0')
        WinDrawTruncChars(labelP, (Int16)StrLen(labelP), x,
                         y + FntLineHeight(), width);
    FntSetFont(previousFont);
}

void CanWeatherRedrawCitySelection(const AppState *stateP)
{
    FormType *formP = FrmGetActiveForm();
    RectangleType bounds;
    FrmGetObjectBounds(formP, FrmGetObjectIndex(formP, CitySelectionGadget),
                       &bounds);
    CanWeatherDrawCitySelection(stateP, &bounds);
}

void CanWeatherSearchCities(AppState *stateP)
{
    FormType *formP = FrmGetActiveForm();
    UInt16 fieldIndex = FrmGetObjectIndex(formP, CitySearchField);
    UInt16 listIndex = FrmGetObjectIndex(formP, CityResultsList);
    FieldType *fieldP = (FieldType *)FrmGetObjectPtr(formP, fieldIndex);
    ListType *listP = (ListType *)FrmGetObjectPtr(formP, listIndex);
    const Char *queryP = FldGetTextPtr(fieldP);
    UInt8 query[CityQueryMaxChars];
    UInt16 queryLength = FldGetTextLength(fieldP);
    UInt16 index;
    MemHandle catalogH;
    const UInt8 *dataP;
    const UInt8 *endP;
    UInt16 recordCount;
    UInt16 record;
    UInt16 totalMatches = 0;
    Char status[32];
    stateP->cityResultCount = 0;
    LstSetListChoices(listP, 0, 0);
    CanWeatherRedrawCitySelection(stateP);
    if (queryP == 0 || queryLength < 2 || queryLength > sizeof(query)) {
        CanWeatherSetCityStatus("Enter at least 2 characters");
        LstDrawList(listP);
        return;
    }
    for (index = 0; index < queryLength; index++)
        query[index] = FoldAscii((UInt8)queryP[index]);
    catalogH = DmGetResource('city', CityCatalog);
    if (catalogH == 0) {
        CanWeatherSetCityStatus("City catalog unavailable");
        return;
    }
    dataP = (const UInt8 *)MemHandleLock(catalogH);
    if (dataP == 0 || MemHandleSize(catalogH) < 2) {
        if (dataP != 0) MemHandleUnlock(catalogH);
        DmReleaseResource(catalogH);
        CanWeatherSetCityStatus("City catalog unavailable");
        return;
    }
    endP = dataP + MemHandleSize(catalogH);
    recordCount = ((UInt16)dataP[0] << 8) | dataP[1];
    dataP += 2;
    for (record = 0; record < recordCount && endP - dataP >= 2; record++) {
        UInt16 idLength = *dataP++;
        UInt16 nameLength = *dataP++;
        const UInt8 *idP = dataP;
        const UInt8 *nameP;
        if (endP - dataP < idLength + nameLength) break;
        nameP = dataP + idLength;
        if (ContainsCaseless(nameP, nameLength, query, queryLength)) {
            totalMatches++;
            if (stateP->cityResultCount < CITY_MAX_RESULTS) {
                UInt16 result = stateP->cityResultCount++;
                UInt16 copyLength = idLength < sizeof(stateP->cityResultIds[0])
                    ? idLength : sizeof(stateP->cityResultIds[0]) - 1;
                MemMove(stateP->cityResultIds[result], idP, copyLength);
                stateP->cityResultIds[result][copyLength] = '\0';
                copyLength = nameLength < sizeof(stateP->cityResultLabels[0])
                    ? nameLength : sizeof(stateP->cityResultLabels[0]) - 1;
                MemMove(stateP->cityResultLabels[result], nameP, copyLength);
                stateP->cityResultLabels[result][copyLength] = '\0';
                stateP->cityResultChoices[result] =
                    stateP->cityResultLabels[result];
            }
        }
        dataP = nameP + nameLength;
    }
    MemHandleUnlock(catalogH);
    DmReleaseResource(catalogH);
    LstSetListChoices(listP, stateP->cityResultChoices,
                      stateP->cityResultCount);
    LstSetSelection(listP, noListSelection);
    LstDrawList(listP);
    if (totalMatches == 0) {
        CanWeatherSetCityStatus("No matching cities");
    } else {
        StrPrintF(status, totalMatches > CITY_MAX_RESULTS
            ? "%u matches; first %u shown" : "%u matching cities",
            totalMatches, CITY_MAX_RESULTS);
        CanWeatherSetCityStatus(status);
    }
}

static void SaveCityPreference(const Char *cityIdP)
{
    Char preference[12];
    StrNCopy(preference, cityIdP, sizeof(preference) - 1);
    preference[sizeof(preference) - 1] = '\0';
    PrefSetAppPreferences(APP_CREATOR, 0, CITY_PREF_VERSION, preference,
                          sizeof(preference), true);
}

void CanWeatherLoadCityPreference(AppState *stateP)
{
    UInt16 size = sizeof(stateP->cityId);
    Int16 version = PrefGetAppPreferences(APP_CREATOR, 0, stateP->cityId,
                                         &size, true);
    if (version != CITY_PREF_VERSION || size != sizeof(stateP->cityId) ||
        stateP->cityId[0] == '\0')
        StrCopy(stateP->cityId, DEFAULT_CITY_ID);
    stateP->cityId[sizeof(stateP->cityId) - 1] = '\0';
}

Boolean CanWeatherUseSelectedCity(AppState *stateP)
{
    FormType *formP = FrmGetActiveForm();
    UInt16 listIndex = FrmGetObjectIndex(formP, CityResultsList);
    ListType *listP = (ListType *)FrmGetObjectPtr(formP, listIndex);
    Int16 selection = LstGetSelection(listP);
    if (selection == noListSelection || selection < 0 ||
        (UInt16)selection >= stateP->cityResultCount) {
        CanWeatherSetCityStatus("Select a city from the list");
        return false;
    }
    StrCopy(stateP->cityId, stateP->cityResultIds[selection]);
    SaveCityPreference(stateP->cityId);
    return true;
}
