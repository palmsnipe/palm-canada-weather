#ifndef CANWEATHER_CITY_SEARCH_H
#define CANWEATHER_CITY_SEARCH_H

#include <PalmOS.h>

#include "canweather_state.h"

void CanWeatherSetCityStatus(const Char *textP);
void CanWeatherDrawCityChoice(Int16 item, RectangleType *boundsP,
                             Char **choicesPP);
void CanWeatherDrawCitySelection(const AppState *stateP,
                                  const RectangleType *boundsP);
void CanWeatherRedrawCitySelection(const AppState *stateP);
void CanWeatherSearchCities(AppState *stateP);
void CanWeatherLoadCityPreference(AppState *stateP);
Boolean CanWeatherUseSelectedCity(AppState *stateP);

#endif
