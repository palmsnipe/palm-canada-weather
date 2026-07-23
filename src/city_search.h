#ifndef CANWEATHER_CITY_SEARCH_H
#define CANWEATHER_CITY_SEARCH_H

#include <PalmOS.h>

#include "canweather_state.h"

void CanWeatherSetCityStatus(const Char *textP);
void CanWeatherSearchCities(AppState *stateP);
void CanWeatherLoadCityPreference(AppState *stateP);
Boolean CanWeatherUseSelectedCity(AppState *stateP);

#endif
