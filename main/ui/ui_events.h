/**
 * @file ui_events.h
 * What screens ask the rest of the firmware to do. Implemented in main/impl, usually by publishing a command event.
 * tools/ui_check/scenarios.c has versions that do nothing, so add new ones there too.
 */
#pragma once

#include <stdbool.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A screen was just created: fill in the current time, battery and so on. In UiTask.cpp. */
void ui_event_opened(void);

/* The buttons of WifiStatusScreen. In ui_events.cpp.
 * Cancel stops joining. Retry joins the same network again, and returns false if it was forgotten since. */
void ui_event_wifi_cancel(void);
bool ui_event_wifi_retry(void);

/* What WifiListScreen and WifiStatusScreen ask for. In ui_events.cpp.
 * Scan looks for networks again, and the list comes back through ui_WifiListScreen_set. It does nothing while the screen
 * is off. The password is empty for an open network. join_saved returns false if the network was forgotten since. */
void ui_event_wifi_scan(void);
void ui_event_wifi_join(const char * name, const char * password);
bool ui_event_wifi_join_saved(const char * name);

/* Ask the user if this saved network should be forgotten, and do so after a yes. password says if one is saved with it.
 * In UiTask.cpp. */
void ui_event_wifi_forget(const char * name, bool password);

/* The user changed a setting. In ui_events.cpp, as are the others below. */
void ui_event_set_volume(int percent);
void ui_event_set_muted(bool muted);
void ui_event_set_brightness(int percent);
void ui_event_set_dim_after(int seconds);
void ui_event_set_off_after(int seconds);

/* Find out how full the SD card and the internal storage are. The answer goes to ui_StorageScreen_set, and can take
 * seconds. */
void ui_event_measure_storage(void);

/* Ask the user if everything should be erased, and do so after a yes. */
void ui_event_factory_reset(void);

/* ---- Time zones, for TimezoneScreen. In ui_zones.cpp ----
 * Regions are numbered from 0, North America, to UI_ZONE_REGIONS - 1, Pacific, in the order of the rows on
 * TimezoneScreen, and the cities of a region from 0, in alphabetical order. */
#define UI_ZONE_REGIONS 7

const char * ui_event_zone_region(int region);      /* Such as "North America" */
int ui_event_zone_count(int region);
const char * ui_event_zone_city(int region, int city);  /* Such as "New York". "" if there is no such city */

typedef struct {
    bool automatic;          /* Otherwise chosen by hand */
    int region, city;        /* The one chosen by hand. Both -1 if there is none */
    const char * found_city; /* Of the zone found from the internet, also while another is chosen. NULL if none */
} ui_zone_choice_t;

void ui_event_zone_choice(ui_zone_choice_t * choice);

/* The time there now, such as "7:41 PM" or "19:41", or "--:--" while it is unknown. With a region of -1, in the zone that
 * was found from the internet connection. */
void ui_event_zone_time(int region, int city, char * text, size_t size);

void ui_event_set_zone(int region, int city);  /* A region of -1 means automatic */

/* ---- The clock, for ClockSettingsScreen. In ui_clock.cpp ---- */
typedef struct {
    int year, month, day; /* month and day from 1 */
    int hour, minute;     /* 0 to 23, and 0 to 59 */
} ui_date_time_t;

/* The local time now. False, and time is unchanged, while it is unknown. */
bool ui_event_clock_now(ui_date_time_t * time);

/* Set the clock by hand, in local time. It counts until the next answer of the time server.
 * set_date keeps the time of day, and does nothing while that is unknown. */
void ui_event_set_time(const ui_date_time_t * time);
void ui_event_set_date(int year, int month, int day);

void ui_event_set_hour_24(bool on); /* In ui_events.cpp */

/* Example: void ui_event_play_pause(lv_event_t * e); */

#ifdef __cplusplus
}
#endif
