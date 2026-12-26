/**
 * @file ui_events.h
 * What screens ask the rest of the firmware to do. Implemented in main/impl, usually by publishing a command event.
 * tools/ui_check/scenarios.c has versions that do nothing, so add new ones there too.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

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

/* The controls of NowPlayingScreen, which steer the music. In NowPlaying.cpp. */
typedef enum { UI_REPEAT_OFF, UI_REPEAT_ALL, UI_REPEAT_ONE } ui_repeat_t;

void ui_event_play_pause(void);
void ui_event_previous(void);
void ui_event_next(void);
void ui_event_set_shuffle(bool shuffle);
void ui_event_set_repeat(ui_repeat_t repeat);
void ui_event_seek(uint32_t seconds);  /* From the start of the song */

#ifdef __cplusplus
}
#endif
