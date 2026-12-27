/**
 * @file ui_TimezoneScreen.h
 * Choosing the time zone by hand. TimezoneScreen has Automatic and the regions, and a region opens
 * TimezoneCitiesScreen with its cities. Tapping Automatic or a city chooses it at once. What they show comes from the
 * ui_event_zone functions in ../ui_events.h.
 */
#pragma once
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_TimezoneScreen;

/* The cities of the region that ui_TimezoneCitiesScreen_open asked for last. */
extern const ui_screen_t ui_TimezoneCitiesScreen;
void ui_TimezoneCitiesScreen_open(int region);

/* A minute passed, or the choice, the zone that was found or 12 / 24 hours changed. Does nothing while both are closed. */
void ui_TimezoneScreen_refresh(void);

#ifdef __cplusplus
}
#endif
