/**
 * @file ui_RadioStationsScreen.h
 * The saved radio stations. Figma frames 58756:665 (list), 58756:754 (empty) and 58756:761 (no-wifi).
 *
 * Tapping a station plays it and opens NowPlayingScreen. Holding one asks to remove it, see ui_event_radio_remove.
 */
#pragma once

#include <stdbool.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_STATIONS_MAX        32
#define UI_STATION_NAME_LENGTH 64  /* In bytes */

/* The stations in the order to show them. They are copied. wifi is false if there is no network to play them over, and
 * then the screen says so instead. Until the first call it shows only its title. Does nothing while the screen is
 * closed. A finger that is on the screen when it changes does nothing until it is lifted. */
void ui_RadioStationsScreen_set(const char * const * names, int count, bool wifi);

/* Marks the station that the radio is on, or none with -1. */
void ui_RadioStationsScreen_set_playing(int station, bool connecting);

extern const ui_screen_t ui_RadioStationsScreen;

#ifdef __cplusplus
}
#endif
