/**
 * @file ui_WeatherScreen.h
 * The weather outside. Figma frames 58787:1085 (ready), 58787:1107 (sunny), 58787:1131 (cold-night), 58787:1148 (old),
 * 58787:1167 (loading), 58787:1172 (no-wifi), 58787:1185 (no-place) and 58787:1192 (no-answer).
 *
 * It asks ui_event_weather_now twice a second while it is open. The place at the top opens WeatherSettingsScreen.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_WeatherScreen;

#ifdef __cplusplus
}
#endif
