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

/* ---- Bluetooth headphones, for BluetoothDevicesScreen, BluetoothAddScreen and BluetoothStatusScreen ----
 * In HeadphonesList.cpp. What comes of it is shown with ui_BluetoothDevicesScreen_set, ui_BluetoothAddScreen_set and
 * ui_BluetoothStatusScreen_set. */
typedef struct {
    uint8_t address[6];  /* Tells them apart */
    char name[33];
    bool paired;
    bool connecting, connected;  /* Not both */
    int8_t battery;              /* In percent. -1 while it is unknown */
} ui_headphones_t;

void ui_event_set_bluetooth(bool on);  /* In ui_events.cpp */

/* Looks for headphones for about 30 seconds, or stops that. */
void ui_event_headphones_scan(bool on);

/* Before ui_open(&ui_BluetoothStatusScreen), which then shows how it goes. Pairs with them first if needed. Does nothing
 * more if they are connected already. Retry is for the same ones again, and disconnect also ends a try to connect. */
void ui_event_headphones_connect(const ui_headphones_t * headphones);
void ui_event_headphones_retry(void);
void ui_event_headphones_disconnect(void);

/* Asks the user if these should be forgotten, and does so after a yes. */
void ui_event_headphones_forget(const ui_headphones_t * headphones);

/* The buttons of RingingScreen. In UiTask.cpp. Stop ends all that rings. Snooze has ringing alarms come back later, and
 * stops a ringing timer. */
void ui_event_ringing_stop(void);
void ui_event_ringing_snooze(void);

/* What AlarmListScreen asks for. In AlarmList.cpp. Every change comes back through ui_AlarmListScreen_set.
 * hour is from 0 to 23, and days are UI_ALARM_DAY bits. A changed alarm is on. delete asks the user first, and does so
 * after a yes. The last one is for when the user wants to add to a list that is full. */
void ui_event_alarm_add(int hour, int minute, uint8_t days);
void ui_event_alarm_change(uint32_t id, int hour, int minute, uint8_t days);
void ui_event_alarm_turn(uint32_t id, bool on);
void ui_event_alarm_delete(uint32_t id);
void ui_event_alarm_full(void);

/* The user changed a setting. In ui_events.cpp, as are the others below. */
void ui_event_set_volume(int percent);  // Of the speaker or the headphones, whichever plays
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

/* ToDoScreen. Every change comes back through ui_ToDoScreen_set. An empty text deletes the item. The last one is for
 * when the user wants to add to a list that is full. */
void ui_event_todo_add(const char * text);
void ui_event_todo_edit(uint32_t id, const char * text);
void ui_event_todo_tick(uint32_t id, bool ticked);
void ui_event_todo_full(void);

/* TimerSetScreen. A new timer replaces the one there was. False if it could not be started. The custom time is the one
 * to offer next time, and active is true while a timer runs or is paused. */
bool ui_event_timer_start(uint32_t seconds);
void ui_event_set_timer_custom(int seconds);
bool ui_event_timer_active(void);

/* The same screen's sleep timer: the same timer, but at its end the music or the radio fades out and stops, and nothing
 * rings. for_song is for the end of the song that plays, and returns false if none does. */
typedef enum {
    UI_SOUND_NONE,
    UI_SOUND_MUSIC,
    UI_SOUND_RADIO,
} ui_sound_t;

ui_sound_t ui_event_sound_on(void);  /* What plays now */
bool ui_event_sleep_timer_start(uint32_t seconds);
bool ui_event_sleep_timer_start_for_song(void);

/* The timer, for TimerRunningScreen and the mark on other screens, which ask often. It counts whatever is open. */
typedef enum {
    UI_TIMER_NONE,
    UI_TIMER_RUNNING,
    UI_TIMER_PAUSED,
    UI_TIMER_FINISHED,  /* It rings, or rang in the last minutes, and can be started again */
} ui_timer_state_t;

typedef enum {
    UI_TIMER_RINGS,
    UI_TIMER_STOPS_MUSIC,
    UI_TIMER_STOPS_AFTER_SONG,  /* It follows the song, and cannot be paused */
} ui_timer_end_t;

typedef struct {
    ui_timer_state_t state;
    uint32_t seconds;  /* How long it was set to, or the song is. 0 if the song's length is unknown */
    uint32_t left_ms;
    ui_timer_end_t end;
} ui_timer_t;

void ui_event_timer_now(ui_timer_t * timer);
void ui_event_timer_pause(void);
void ui_event_timer_resume(void);
void ui_event_timer_cancel(void);  /* Also forgets one that finished */

/* UploadScreen opens and closes: turn the upload page on and off. The device's own Wi-Fi goes with it. */
void ui_event_upload_on(void);
void ui_event_upload_off(void);

/* PhoneSetupScreen opens and closes: turn the setup of Wi-Fi from a phone on and off. Off also stops joining. */
void ui_event_setup_on(void);
void ui_event_setup_off(void);

/* MessagesScreen and MessagesSettingsScreen. The first is for when the user sees messages that were unread. The bedtime is
 * in minutes since midnight. clear_moods asks the user, and erases every mood after a yes. It is in UiTask.cpp. */
void ui_event_messages_read(void);
void ui_event_set_messages(bool on);
void ui_event_set_ask_mood(bool on);
void ui_event_set_bedtime(int minute);
void ui_event_clear_moods(void);
/* The user does not want to be asked for a mood today. In ui_events.cpp. */
void ui_event_mood_skip(void);

typedef enum { UI_MOOD_NONE, UI_MOOD_SAD, UI_MOOD_NEUTRAL, UI_MOOD_HAPPY } ui_mood_t;

/* The user chose the mood of today. False if it was not taken, because the date is unknown. In ui_events.cpp. */
bool ui_event_mood_choose(ui_mood_t mood);

/* A week of moods, from Monday to Sunday */
typedef struct {
    ui_mood_t moods[7];
    int days;           /* How many of the days have begun, from 0 to 7. Those after them are in the future */
    bool present;       /* The last day that has begun is today */
    bool earlier;       /* There is a week before this one to look at */
    struct {
        int month, day; /* From 1 */
    } first, last;      /* The dates of Monday and Sunday */
} ui_mood_week_t;

/* The moods of this week, or of so many weeks ago. False if there is nothing to look at then, such as after the moods were
 * cleared. In UiTask.cpp. */
bool ui_event_mood_week(int weeks_ago, ui_mood_week_t * week);

/* ColorPickerScreen. In ui_events.cpp.
 * unlocked says if the user may choose a colour. days is how many days in a row the whole to-do list was finished. Seven
 * unlock the colours for good. set_theme remembers the colour, a hue from 0 to 359 or UI_THEME_ORIGINAL. */
bool ui_event_colours_unlocked(int * days);
void ui_event_set_theme(int hue);

/* The controls of NowPlayingScreen. The first three steer the radio while that is what the screen shows, and otherwise
 * the music. In NowPlaying.cpp. */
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

/* LibraryScreen, in SongList.cpp. It lists the songs of the card, all of them by title or a folder's in track order, and
 * numbers them from 0. */
#define UI_ALL_SONGS 0     /* The playlist with every song */
#define UI_SONG_LETTERS 28 /* What "Jump to" offers: '#' for digits and symbols, 'A' to 'Z', and all sorted after Z */

typedef struct {
    uint32_t id;         /* Stays with the song while the device runs. Never 0 */
    const char * title;  /* Both until the next ui_event_song or ui_event_songs */
    const char * artist; /* "" if unknown */
} ui_song_t;

int ui_event_songs(uint32_t playlist);               /* Lists them again, which sorts. Returns how many there are */
bool ui_event_song(int song, ui_song_t * info);      /* False if it is gone */
int ui_event_song_position(uint32_t id);             /* Its number in the list, or -1 */
int ui_event_song_letter(int letter);                /* The first song of a letter, or -1. Only for all songs */
void ui_event_song_play(uint32_t playlist, uint32_t id);  /* The playlist, from this song */
void ui_event_song_play_next(uint32_t id);
void ui_event_songs_closed(void);                    /* Lets go of the list */

/* RadioStationsScreen, in StationList.cpp. Stations are counted from 0, in the order that ui_RadioStationsScreen_set got
 * them. play returns false if the station was removed since. remove asks the user first, and does it after a yes. */
bool ui_event_radio_play(int station);
void ui_event_radio_remove(int station);

/* ---- The weather, for WeatherScreen and the screens that it leads to. In ui_weather.cpp ---- */
typedef enum {
    UI_WEATHER_LOADING,
    UI_WEATHER_READY,
    UI_WEATHER_NO_WIFI,
    UI_WEATHER_NO_PLACE,   /* Where the device is could not be found */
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
    /* The rest only if it is UI_WEATHER_READY */
    ui_sky_t sky;
    bool night;
    const char * text;     /* Such as "Light rain" */
    int degrees;           /* In the unit that the user chose */
    bool freezing;         /* 0 degrees Celsius or less */
    uint32_t age_minutes;
    bool late;             /* There should be a newer one by now */
    bool connected;        /* To the internet */
} ui_weather_t;

/* The weather now. The screen asks often, because its age changes all the time. */
void ui_event_weather_now(ui_weather_t * weather);
void ui_event_weather_watch(bool watching);  /* WeatherScreen opened or closed */

bool ui_event_fahrenheit(void);
void ui_event_set_fahrenheit(bool on);

typedef struct {
    char name[64];
    char detail[64];  /* Such as "British Columbia, Canada". May be empty */
} ui_city_t;

typedef struct {
    bool automatic;
    ui_city_t chosen;  /* Only if it is not automatic */
    char found[64];    /* The place that was found by itself, or empty */
} ui_weather_place_t;

void ui_event_weather_place(ui_weather_place_t * place);
void ui_event_weather_automatic(void);

/* Look for a city by its name. The cities that were found are numbered from 0. choose returns false if it is gone. */
typedef enum {
    UI_CITIES_SEARCHING,
    UI_CITIES_FOUND,
    UI_CITIES_NONE,
    UI_CITIES_NO_ANSWER,
} ui_cities_t;

void ui_event_city_search(const char * name);
ui_cities_t ui_event_city_state(void);
int ui_event_city_count(void);
bool ui_event_city(int i, ui_city_t * city);
bool ui_event_city_choose(int i);

/* ---- The next event of the calendar, for CalendarScreen and the clock. In ui_calendar.cpp ---- */
typedef enum {
    UI_CALENDAR_LOADING,
    UI_CALENDAR_READY,
    UI_CALENDAR_NOT_SET_UP,
    UI_CALENDAR_NO_WIFI,
    UI_CALENDAR_BAD_LINK,
    UI_CALENDAR_NO_ANSWER,
} ui_calendar_state_t;

typedef enum {
    UI_EVENT_NEXT,           /* The next one today */
    UI_EVENT_NOW,            /* It has begun */
    UI_EVENT_WHOLE_DAY,      /* Today, without a time */
    UI_EVENT_NOTHING_TODAY,  /* No other is left today */
} ui_event_show_t;

typedef struct {
    ui_calendar_state_t state;
    /* The rest only if it is UI_CALENDAR_READY */
    ui_event_show_t show;
    bool hour_24;
    char name[96];             /* Not with UI_EVENT_NOTHING_TODAY */
    ui_date_time_t start, end; /* With UI_EVENT_NEXT and UI_EVENT_NOW, in local time */
    uint32_t minutes;          /* Until it starts, or with UI_EVENT_NOW until it ends. At least 1 */
    int more_whole_days;       /* With UI_EVENT_WHOLE_DAY, how many others today has */
    /* After UI_EVENT_NOW the next one today, and with UI_EVENT_NOTHING_TODAY the next one at all */
    bool has_then;
    char then_name[96];
    ui_date_time_t then;
    bool then_whole_day;
    int then_days;             /* From today. 1 is tomorrow */
    int then_weekday;          /* 0 is Sunday */
    int days_ahead;            /* How many days are known */
    uint32_t age_minutes;
    bool late;                 /* It should have been read again by now */
    bool connected;            /* To the internet */
} ui_calendar_t;

/* What the calendar has now. The screen asks often, because the time goes on. */
void ui_event_calendar_now(ui_calendar_t * calendar);
void ui_event_calendar_watch(bool watching);  /* CalendarScreen opened or closed */

/* Example: void ui_event_play_pause(lv_event_t * e); */

#ifdef __cplusplus
}
#endif
