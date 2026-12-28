// Stands in for main/ui/ui_events.h, without LVGL, in system_tests.cpp, cover_flow_tests.cpp,
// timezone_tests.cpp, weather_tests.cpp and calendar_tests.cpp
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

typedef enum {
    UI_WEATHER_LOADING,
    UI_WEATHER_READY,
    UI_WEATHER_NO_WIFI,
    UI_WEATHER_NO_PLACE,
    UI_WEATHER_NO_ANSWER,
} ui_weather_state_t;
typedef enum {
    UI_SKY_CLEAR,
    UI_SKY_PARTLY_CLOUDY,
    UI_SKY_CLOUDY,
    UI_SKY_FOG,
    UI_SKY_RAIN,
    UI_SKY_SNOW,
    UI_SKY_THUNDER,
} ui_sky_t;
typedef struct {
    ui_weather_state_t state;
    char place[64];
    ui_sky_t sky;
    bool night;
    const char* text;
    int degrees;
    bool freezing;
    uint32_t age_minutes;
    bool late;
    bool connected;
} ui_weather_t;
void ui_event_weather_now(ui_weather_t* weather);
void ui_event_weather_watch(bool watching);
bool ui_event_fahrenheit(void);
void ui_event_set_fahrenheit(bool on);
typedef struct {
    char name[64];
    char detail[64];
} ui_city_t;
typedef struct {
    bool automatic;
    ui_city_t chosen;
    char found[64];
} ui_weather_place_t;
void ui_event_weather_place(ui_weather_place_t* place);
void ui_event_weather_automatic(void);
typedef enum {
    UI_CITIES_SEARCHING,
    UI_CITIES_FOUND,
    UI_CITIES_NONE,
    UI_CITIES_NO_ANSWER,
} ui_cities_t;
void ui_event_city_search(const char* name);
ui_cities_t ui_event_city_state(void);
int ui_event_city_count(void);
bool ui_event_city(int i, ui_city_t* city);
bool ui_event_city_choose(int i);
typedef enum {
    UI_CALENDAR_LOADING,
    UI_CALENDAR_READY,
    UI_CALENDAR_NOT_SET_UP,
    UI_CALENDAR_NO_WIFI,
    UI_CALENDAR_BAD_LINK,
    UI_CALENDAR_NO_ANSWER,
} ui_calendar_state_t;
typedef enum {
    UI_EVENT_NEXT,
    UI_EVENT_NOW,
    UI_EVENT_WHOLE_DAY,
    UI_EVENT_NOTHING_TODAY,
} ui_event_show_t;
typedef struct {
    ui_calendar_state_t state;
    ui_event_show_t show;
    bool hour_24;
    char name[96];
    ui_date_time_t start, end;
    uint32_t minutes;
    int more_whole_days;
    bool has_then;
    char then_name[96];
    ui_date_time_t then;
    bool then_whole_day;
    int then_days;
    int then_weekday;
    int days_ahead;
    uint32_t age_minutes;
    bool late;
    bool connected;
} ui_calendar_t;
void ui_event_calendar_now(ui_calendar_t* calendar);
void ui_event_calendar_watch(bool watching);
