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

/* Example: void ui_event_play_pause(lv_event_t * e); */

#ifdef __cplusplus
}
#endif
