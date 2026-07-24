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
                                const Char *queryP)
{
    UInt16 queryLength = StrLen(queryP);
    UInt16 start;
    if (queryLength == 0 || queryLength > textLength) return false;
    for (start = 0; start + queryLength <= textLength; start++) {
        UInt16 index;
        for (index = 0; index < queryLength; index++)
            if (FoldAscii(textP[start + index]) !=
                FoldAscii((UInt8)queryP[index])) break;
        if (index == queryLength) return true;
    }
    return false;
}

void CanWeatherSetCityStatus(const Char *textP)
{
    FormType *formP = FrmGetActiveForm();
    FrmCopyLabel(formP, CityStatusLabel, textP);
}

void CanWeatherSearchCities(AppState *stateP)
{
    FormType *formP = FrmGetActiveForm();
    UInt16 fieldIndex = FrmGetObjectIndex(formP, CitySearchField);
    UInt16 listIndex = FrmGetObjectIndex(formP, CityResultsList);
    FieldType *fieldP = (FieldType *)FrmGetObjectPtr(formP, fieldIndex);
    ListType *listP = (ListType *)FrmGetObjectPtr(formP, listIndex);
    const Char *queryP = FldGetTextPtr(fieldP);
    MemHandle catalogH;
    const UInt8 *dataP;
    const UInt8 *endP;
    UInt16 recordCount;
    UInt16 record;
    UInt16 totalMatches = 0;
    Char status[32];
    stateP->cityResultCount = 0;
    LstSetListChoices(listP, 0, 0);
    if (queryP == 0 || StrLen(queryP) < 2) {
        CanWeatherSetCityStatus("Enter at least 2 characters");
        LstDrawList(listP);
        return;
    }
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
    for (record = 0; record < recordCount && dataP + 2 <= endP; record++) {
        UInt16 idLength = *dataP++;
        UInt16 nameLength = *dataP++;
        const UInt8 *idP = dataP;
        const UInt8 *nameP = dataP + idLength;
        if (nameP + nameLength > endP) break;
        if (ContainsCaseless(nameP, nameLength, queryP)) {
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
