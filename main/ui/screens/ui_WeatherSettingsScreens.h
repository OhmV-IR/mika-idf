/**
 * @file ui_WeatherSettingsScreens.h
 * What WeatherScreen leads to: its settings, the place whose weather it shows, and the cities that a name stands for.
 * Figma frames 58788:1056 (WeatherSettingsScreen), 58788:1087 and 58788:1151 (WeatherPlaceScreen: automatic, by-hand),
 * 58788:1216, 58788:1281, 58788:1286 and 58788:1293 (WeatherCityScreen: list, searching, none, no-answer).
 *
 * Choosing a city, or the automatic place, takes effect at once. A city leads back to WeatherScreen.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_WeatherSettingsScreen;
extern const ui_screen_t ui_WeatherPlaceScreen;
extern const ui_screen_t ui_WeatherCityScreen;  /* Shows what the last ui_event_city_search found */

#ifdef __cplusplus
}
#endif
