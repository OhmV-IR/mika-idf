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
void ui_event_set_volume_limit(int percent);
void ui_event_set_bass(int decibels);
void ui_event_set_mid(int decibels);
void ui_event_set_treble(int decibels);
void ui_event_reset_tone(void); /* Bass, mid and treble back to their defaults */

/* A playlist of ui_PlaylistsScreen was tapped: play it from the start. */
void ui_event_play_playlist(uint32_t playlist);

/* Find out how full the SD card and the internal storage are. The answer goes to ui_StorageScreen_set, and can take
 * seconds. */
void ui_event_measure_storage(void);

/* Ask the user if everything should be erased, and do so after a yes. */
void ui_event_factory_reset(void);

/* ToDoScreen. Every change comes back through ui_ToDoScreen_set. An empty text deletes the item. The last one is for
 * when the user wants to add to a list that is full. */
void ui_event_todo_add(const char * text);
void ui_event_todo_edit(uint32_t id, const char * text);
void ui_event_todo_tick(uint32_t id, bool ticked);
void ui_event_todo_full(void);

/* The controls of NowPlayingScreen, which steer the music. In NowPlaying.cpp. */
typedef enum { UI_REPEAT_OFF, UI_REPEAT_ALL, UI_REPEAT_ONE } ui_repeat_t;

void ui_event_play_pause(void);
void ui_event_previous(void);
void ui_event_next(void);
void ui_event_set_shuffle(bool shuffle);
void ui_event_set_repeat(ui_repeat_t repeat);
void ui_event_seek(uint32_t seconds);  /* From the start of the song */
/* CoverFlowScreen, in CoverFlow.cpp. An album is a folder of the card with songs. They are counted from 0. */
#define UI_ALBUM_COVER_SLOTS 8

int ui_event_albums(void);                    /* Reads the albums again and returns how many there are */
uint32_t ui_event_album_id(int album);        /* A number that stays with the album while the device runs */
const char * ui_event_album_name(int album);  /* Until the next ui_event_albums or ui_event_albums_closed */
const char * ui_event_album_song(int album);  /* The song that plays, if it is of this album, else its first one */
int ui_event_album_playing(void);             /* The album of the player's song, or -1 */

/* The cover in RGB565, size * size pixels, or NULL while there is none. Each slot keeps one picture of each size, until
 * the next call with that slot and size. Album -1 lets it go. size is 88 or 105 */
const uint16_t * ui_event_album_cover(int album, int slot, int size);

void ui_event_album_play(int album);
void ui_event_albums_closed(void);            /* Lets go of the albums and all covers */

/* Example: void ui_event_play_pause(lv_event_t * e); */

#ifdef __cplusplus
}
#endif
