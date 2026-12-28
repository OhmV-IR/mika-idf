// Stands in for main/ui/ui_events.h, without LVGL, in system_tests.cpp, cover_flow_tests.cpp and timezone_tests.cpp
#pragma once
#include <cstddef>
#include <cstdint>

#define UI_ZONE_REGIONS 7
typedef struct {
    bool automatic;
    int region, city;
    const char* found_city;
} ui_zone_choice_t;
const char* ui_event_zone_region(int region);
int ui_event_zone_count(int region);
const char* ui_event_zone_city(int region, int city);
void ui_event_zone_choice(ui_zone_choice_t* choice);
void ui_event_zone_time(int region, int city, char* text, size_t size);
void ui_event_set_zone(int region, int city);

typedef struct {
    int year, month, day;
    int hour, minute;
} ui_date_time_t;
bool ui_event_clock_now(ui_date_time_t* time);
void ui_event_set_time(const ui_date_time_t* time);
void ui_event_set_date(int year, int month, int day);
void ui_event_set_hour_24(bool on);

#define UI_ALL_SONGS 0
#define UI_SONG_LETTERS 28
typedef struct {
    uint32_t id;
    const char* title;
    const char* artist;
} ui_song_t;
int ui_event_songs(uint32_t playlist);
bool ui_event_song(int song, ui_song_t* info);
int ui_event_song_position(uint32_t id);
int ui_event_song_letter(int letter);
void ui_event_song_play(uint32_t playlist, uint32_t id);
void ui_event_song_play_next(uint32_t id);
void ui_event_songs_closed(void);

void ui_event_set_brightness(int percent);
void ui_event_set_dim_after(int seconds);
void ui_event_set_off_after(int seconds);
void ui_event_set_volume_limit(int percent);
void ui_event_set_bass(int decibels);
void ui_event_set_mid(int decibels);
void ui_event_set_treble(int decibels);
void ui_event_reset_tone(void);
void ui_event_play_playlist(uint32_t playlist);
void ui_event_measure_storage(void);
void ui_event_factory_reset(void);
void ui_event_todo_add(const char* text);
void ui_event_todo_edit(uint32_t id, const char* text);
void ui_event_todo_tick(uint32_t id, bool ticked);
void ui_event_todo_full(void);
bool ui_event_timer_start(uint32_t seconds);
void ui_event_set_timer_custom(int seconds);
bool ui_event_timer_active(void);
typedef enum { UI_TIMER_NONE, UI_TIMER_RUNNING, UI_TIMER_PAUSED, UI_TIMER_FINISHED } ui_timer_state_t;
typedef enum { UI_TIMER_RINGS, UI_TIMER_STOPS_MUSIC, UI_TIMER_STOPS_AFTER_SONG } ui_timer_end_t;
typedef struct {
    ui_timer_state_t state;
    uint32_t seconds;
    uint32_t left_ms;
    ui_timer_end_t end;
} ui_timer_t;
typedef enum { UI_SOUND_NONE, UI_SOUND_MUSIC, UI_SOUND_RADIO } ui_sound_t;
ui_sound_t ui_event_sound_on(void);
bool ui_event_sleep_timer_start(uint32_t seconds);
bool ui_event_sleep_timer_start_for_song(void);
void ui_event_timer_now(ui_timer_t* timer);
void ui_event_timer_pause(void);
void ui_event_timer_resume(void);
void ui_event_timer_cancel(void);
void ui_event_upload_on(void);
void ui_event_upload_off(void);
void ui_event_setup_on(void);
void ui_event_setup_off(void);

void ui_event_mood_skip(void);
typedef enum { UI_MOOD_NONE, UI_MOOD_SAD, UI_MOOD_NEUTRAL, UI_MOOD_HAPPY } ui_mood_t;
bool ui_event_mood_choose(ui_mood_t mood);

void ui_event_messages_read(void);
void ui_event_set_messages(bool on);
void ui_event_set_ask_mood(bool on);
void ui_event_set_bedtime(int minute);

bool ui_event_colours_unlocked(int* days);
void ui_event_set_theme(int hue);

#define UI_ALBUM_COVER_SLOTS 8
int ui_event_albums(void);
uint32_t ui_event_album_id(int album);
const char* ui_event_album_name(int album);
const char* ui_event_album_song(int album);
int ui_event_album_playing(void);
const uint16_t* ui_event_album_cover(int album, int slot, int size);
void ui_event_album_play(int album);
void ui_event_albums_closed(void);
void ui_event_wifi_cancel(void);
bool ui_event_wifi_retry(void);
void ui_event_wifi_scan(void);
void ui_event_wifi_join(const char* name, const char* password);
bool ui_event_wifi_join_saved(const char* name);
