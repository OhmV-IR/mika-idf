/**
 * Screens and states the PC renderer can show. Add one row per Figma frame.
 * For a state, put the screen in that state after opening it:
 *
 *   static lv_obj_t * now_playing_paused(void)
 *   {
 *       open(&ui_NowPlayingScreen);
 *       ui_NowPlayingScreen_set_playing(false);
 *       return lv_scr_act();
 *   }
 *   { "NowPlayingScreen", "paused", now_playing_paused },
 *
 * Also define versions of the callbacks declared in main/ui/ui_events.h here, which do nothing or remember what was
 * asked; the real ones live in main/impl.
 */
#include <stdio.h>
#include <string.h>

#include "ui_sim.h"
#include "ui.h"
#include "ui_message_texts.h"
#include "screens/ui_CurvedTitleTestScreens.h"

ui_sim_asked_t ui_sim_asked;

void (*ui_sim_opened)(void);
void ui_event_opened(void)
{
    if(ui_sim_opened) ui_sim_opened();
}
int ui_sim_wifi_cancels, ui_sim_wifi_retries;
bool ui_sim_wifi_forgotten;
void ui_event_wifi_cancel(void) { ui_sim_wifi_cancels++; }
bool ui_event_wifi_retry(void) { ui_sim_wifi_retries++; return !ui_sim_wifi_forgotten; }
ui_sim_wifi_t ui_sim_wifi;
void ui_event_wifi_scan(void) { ui_sim_wifi.scans++; }
void ui_event_wifi_join(const char * name, const char * password)
{
    ui_sim_wifi.joins++;
    lv_snprintf(ui_sim_wifi.name, sizeof(ui_sim_wifi.name), "%s", name);
    lv_snprintf(ui_sim_wifi.password, sizeof(ui_sim_wifi.password), "%s", password);
}
bool ui_event_wifi_join_saved(const char * name)
{
    ui_sim_wifi.saved_joins++;
    lv_snprintf(ui_sim_wifi.name, sizeof(ui_sim_wifi.name), "%s", name);
    return !ui_sim_wifi_forgotten;
}
void ui_event_wifi_forget(const char * name, bool password)
{
    ui_sim_wifi.forgets++;
    ui_sim_wifi.forgets_password = password;
    lv_snprintf(ui_sim_wifi.name, sizeof(ui_sim_wifi.name), "%s", name);
}
ui_sim_bluetooth_t ui_sim_bluetooth;
void ui_event_set_bluetooth(bool on) { ui_sim_bluetooth.on = on; ui_sim_bluetooth.turns++; }
void ui_event_headphones_scan(bool on) { on ? ui_sim_bluetooth.scans++ : ui_sim_bluetooth.scan_ends++; }
void ui_event_headphones_connect(const ui_headphones_t * headphones)
{
    ui_sim_bluetooth.connects++;
    ui_sim_bluetooth.last = *headphones;
    ui_BluetoothStatusScreen_set(headphones->connected ? UI_HEADPHONES_CONNECTED : UI_HEADPHONES_CONNECTING,
                                 headphones->name, headphones->battery);
}
void ui_event_headphones_retry(void)
{
    ui_sim_bluetooth.retries++;
    ui_BluetoothStatusScreen_set(UI_HEADPHONES_CONNECTING, ui_sim_bluetooth.last.name, -1);
}
void ui_event_headphones_disconnect(void) { ui_sim_bluetooth.disconnects++; }
void ui_event_headphones_forget(const ui_headphones_t * headphones)
{
    ui_sim_bluetooth.forgets++;
    ui_sim_bluetooth.last = *headphones;
}
void ui_event_set_volume(int percent) { ui_sim_asked.volume = percent; }
void ui_event_set_muted(bool muted) { ui_sim_asked.muted = muted; }
void ui_event_set_brightness(int percent) { ui_sim_asked.brightness = percent; }
void ui_event_set_dim_after(int seconds) { ui_sim_asked.dim_after = seconds; }
void ui_event_set_off_after(int seconds) { ui_sim_asked.off_after = seconds; }
void ui_event_set_volume_limit(int percent) { ui_sim_asked.volume_limit = percent; }
void ui_event_set_bass(int decibels) { ui_sim_asked.bass = decibels; }
void ui_event_set_mid(int decibels) { ui_sim_asked.mid = decibels; }
void ui_event_set_treble(int decibels) { ui_sim_asked.treble = decibels; }
void ui_event_reset_tone(void) { ui_sim_asked.tone_resets++; }
void ui_event_measure_storage(void) { ui_sim_asked.measured++; }
void ui_event_play_playlist(uint32_t playlist) { ui_sim_asked.playlist_plays++; ui_sim_asked.playlist = playlist; }
void ui_event_mood_skip(void) { ui_sim_asked.mood_skips++; }
bool ui_event_mood_choose(ui_mood_t mood)
{
    if(ui_sim_clock_unknown) return false;
    ui_sim_asked.mood_choices++;
    ui_sim_asked.mood = mood;
    return true;
}
ui_mood_week_t ui_sim_weeks[UI_SIM_WEEKS];
int ui_sim_week_count;
bool ui_event_mood_week(int weeks_ago, ui_mood_week_t * week)
{
    if(weeks_ago >= ui_sim_week_count) return false;
    *week = ui_sim_weeks[weeks_ago];
    return true;
}
void ui_event_factory_reset(void) { ui_sim_asked.resets++; }
void ui_event_ringing_stop(void) { ui_sim_asked.ringing_stops++; }
void ui_event_ringing_snooze(void) { ui_sim_asked.ringing_snoozes++; }
void ui_event_alarm_add(int hour, int minute, uint8_t days)
{
    ui_sim_asked.alarm_adds++;
    ui_sim_asked.alarm_hour = hour;
    ui_sim_asked.alarm_minute = minute;
    ui_sim_asked.alarm_days = days;
}
void ui_event_alarm_change(uint32_t id, int hour, int minute, uint8_t days)
{
    ui_event_alarm_add(hour, minute, days);
    ui_sim_asked.alarm_adds--;
    ui_sim_asked.alarm_changes++;
    ui_sim_asked.alarm_id = id;
}
void ui_event_alarm_turn(uint32_t id, bool on)
{
    ui_sim_asked.alarm_turns++;
    ui_sim_asked.alarm_id = id;
    ui_sim_asked.alarm_on = on;
}
void ui_event_alarm_delete(uint32_t id) { ui_sim_asked.alarm_deletes++; ui_sim_asked.alarm_id = id; }
void ui_event_alarm_full(void) { ui_sim_asked.alarm_full++; }
/* The clock, at the time of the Figma frames of ClockSettingsScreen */
ui_date_time_t ui_sim_clock = { 2026, 12, 26, 14, 41 };
bool ui_sim_clock_unknown;

bool ui_event_clock_now(ui_date_time_t * time)
{
    if(!ui_sim_clock_unknown) *time = ui_sim_clock;
    return !ui_sim_clock_unknown;
}

void ui_event_set_time(const ui_date_time_t * time)
{
    ui_sim_asked.time_sets++;
    ui_sim_asked.time = *time;
}

void ui_event_set_date(int year, int month, int day)
{
    ui_sim_asked.date_sets++;
    ui_sim_asked.time = (ui_date_time_t){ year, month, day, 0, 0 };
}

void ui_event_set_hour_24(bool on)
{
    ui_sim_asked.hour_24 = on;
    ui_ClockSettingsScreen_set_24_hour(on);  /* As main/impl does, by way of the setting */
}

/* The time zones, with the cities and times of the Figma frames of TimezoneScreen */
typedef struct {
    const char * city;
    const char * time;
} zone_city_t;

static const zone_city_t NORTH_AMERICA[] = {
    { "Anchorage", "10:41 AM" }, { "Chicago", "1:41 PM" }, { "Denver", "12:41 PM" }, { "Edmonton", "1:41 PM" },
    { "Halifax", "3:41 PM" }, { "New York", "2:41 PM" },
};
static const zone_city_t SOUTH_AMERICA[] = { { "S\xC3\xA3o Paulo", "4:41 PM" } };
static const zone_city_t EUROPE[] = { { "London", "7:41 PM" } };
static const zone_city_t AFRICA[] = { { "Cairo", "9:41 PM" } };
static const zone_city_t ASIA[] = {
    { "Almaty", "12:41 AM" }, { "Amman", "10:41 PM" }, { "Baghdad", "10:41 PM" }, { "Baku", "11:41 PM" },
    { "Bangkok", "2:41 AM" }, { "Karachi", "12:41 AM" }, { "Kathmandu", "1:26 AM" }, { "Kolkata", "1:11 AM" },
    { "Kuala Lumpur", "3:41 AM" }, { "Kuwait", "10:41 PM" }, { "Manila", "3:41 AM" }, { "Tokyo", "4:41 AM" },
};
static const zone_city_t AUSTRALIA[] = { { "Sydney", "6:41 AM" } };
static const zone_city_t PACIFIC[] = { { "Auckland", "8:41 AM" } };

#define REGION(name, cities) { name, cities, sizeof(cities) / sizeof(cities[0]) }
static const struct {
    const char * name;
    const zone_city_t * cities;
    int count;
} ZONES[UI_ZONE_REGIONS] = {
    REGION("North America", NORTH_AMERICA), REGION("South America", SOUTH_AMERICA), REGION("Europe", EUROPE),
    REGION("Africa", AFRICA), REGION("Asia", ASIA), REGION("Australia", AUSTRALIA), REGION("Pacific", PACIFIC),
};

int ui_sim_zone_cities;
const char * ui_sim_zone_time;
static int s_zone_region = -1, s_zone_city = -1;  /* Chosen by hand */

void ui_sim_zone_choose(int region, int city)
{
    s_zone_region = region;
    s_zone_city = region < 0 ? -1 : city;
}

const char * ui_event_zone_region(int region) { return ZONES[region].name; }
int ui_event_zone_count(int region) { return ui_sim_zone_cities ? ui_sim_zone_cities : ZONES[region].count; }

const char * ui_event_zone_city(int region, int city)
{
    static char many[48];
    if(city < 0 || city >= ui_event_zone_count(region)) return "";
    if(!ui_sim_zone_cities) return ZONES[region].cities[city].city;
    lv_snprintf(many, sizeof(many), "New Salem, North Dakota and more %d", city);
    return many;
}

void ui_event_zone_choice(ui_zone_choice_t * choice)
{
    *choice = (ui_zone_choice_t){ s_zone_region < 0, s_zone_region, s_zone_city, "Toronto" };
}

void ui_event_zone_time(int region, int city, char * text, size_t size)
{
    const char * time = ui_sim_zone_time;
    if(!time) time = region < 0 || ui_sim_zone_cities ? "2:41 PM" : ZONES[region].cities[city].time;
    lv_snprintf(text, (uint32_t)size, "%s", time);
}

void ui_event_set_zone(int region, int city)
{
    ui_sim_asked.zones++;
    ui_sim_asked.zone_region = region;
    ui_sim_asked.zone_city = city;
    ui_sim_zone_choose(region, city);
}

void ui_event_todo_add(const char * text)
{
    ui_sim_asked.todo_adds++;
    lv_snprintf(ui_sim_asked.todo_text, sizeof(ui_sim_asked.todo_text), "%s", text);
}
void ui_event_todo_edit(uint32_t id, const char * text)
{
    ui_sim_asked.todo_edits++;
    ui_sim_asked.todo_id = id;
    lv_snprintf(ui_sim_asked.todo_text, sizeof(ui_sim_asked.todo_text), "%s", text);
}
void ui_event_todo_tick(uint32_t id, bool ticked)
{
    ui_sim_asked.todo_ticks++;
    ui_sim_asked.todo_id = id;
    ui_sim_asked.todo_ticked = ticked;
}
void ui_event_todo_full(void) { ui_sim_asked.todo_full++; }
bool ui_sim_timer_refused;
ui_timer_t ui_sim_timer;
static uint32_t s_timer_seen;  /* When left_ms of a running timer was right */
void ui_sim_timer_set(ui_timer_state_t state, uint32_t seconds, uint32_t left_ms)
{
    ui_sim_timer = (ui_timer_t){ .state = state, .seconds = seconds, .left_ms = left_ms };
    s_timer_seen = lv_tick_get();
}
void ui_event_timer_now(ui_timer_t * timer)
{
    if(ui_sim_timer.state == UI_TIMER_RUNNING) {
        const uint32_t passed = LV_MIN(lv_tick_elaps(s_timer_seen), ui_sim_timer.left_ms);
        const ui_timer_end_t end = ui_sim_timer.end;
        const ui_timer_state_t over = end == UI_TIMER_RINGS ? UI_TIMER_FINISHED : UI_TIMER_NONE;
        ui_sim_timer_set(ui_sim_timer.left_ms == passed ? over : UI_TIMER_RUNNING, ui_sim_timer.seconds,
                         ui_sim_timer.left_ms - passed);
        ui_sim_timer.end = end;
    }
    *timer = ui_sim_timer;
}
bool ui_event_timer_start(uint32_t seconds)
{
    ui_sim_asked.timer_starts++;
    ui_sim_asked.timer_seconds = seconds;
    if(!ui_sim_timer_refused) ui_sim_timer_set(UI_TIMER_RUNNING, seconds, seconds * 1000);
    return !ui_sim_timer_refused;
}
ui_sound_t ui_sim_sound;
ui_sound_t ui_event_sound_on(void) { return ui_sim_sound; }
static bool sleep_timer_start(ui_timer_end_t end, uint32_t seconds, uint32_t shown, uint32_t left)
{
    ui_sim_asked.sleep_starts++;
    ui_sim_asked.sleep_seconds = seconds;
    if(ui_sim_timer_refused) return false;
    ui_sim_timer_set(UI_TIMER_RUNNING, shown, left * 1000);
    ui_sim_timer.end = end;
    return true;
}
bool ui_event_sleep_timer_start(uint32_t seconds)
{
    return sleep_timer_start(UI_TIMER_STOPS_MUSIC, seconds, seconds, seconds);
}
/* The song of SONG in tests.c */
bool ui_event_sleep_timer_start_for_song(void) { return sleep_timer_start(UI_TIMER_STOPS_AFTER_SONG, 0, 204, 121); }
void ui_event_timer_pause(void)
{
    ui_timer_t now;
    ui_event_timer_now(&now);
    if(now.state == UI_TIMER_RUNNING) ui_sim_timer.state = UI_TIMER_PAUSED;
}
void ui_event_timer_resume(void)
{
    if(ui_sim_timer.state != UI_TIMER_PAUSED) return;
    ui_sim_timer.state = UI_TIMER_RUNNING;
    s_timer_seen = lv_tick_get();
}
void ui_event_timer_cancel(void) { ui_sim_timer_set(UI_TIMER_NONE, 0, 0); }
void ui_event_set_timer_custom(int seconds)
{
    ui_sim_asked.timer_custom = seconds;
    ui_TimerSetScreen_set_custom((uint32_t)seconds);  /* As main/impl does, by way of the setting */
}
bool ui_event_timer_active(void)
{
    ui_timer_t now;
    ui_event_timer_now(&now);
    return now.state == UI_TIMER_RUNNING || now.state == UI_TIMER_PAUSED;
}
void ui_event_upload_on(void) { ui_sim_asked.upload_ons++; }
void ui_event_upload_off(void) { ui_sim_asked.upload_offs++; }
void ui_event_setup_on(void) { ui_sim_asked.setup_ons++; }
void ui_event_setup_off(void) { ui_sim_asked.setup_offs++; }
void ui_event_messages_read(void) { ui_sim_asked.messages_read++; }
/* The settings page is told about a change, as main/impl does by way of the settings */
static struct { bool messages, ask_mood, hour_24; int bedtime; } s_mail = { true, true, false, 20 * 60 + 30 };
void ui_sim_show_messages_settings(bool hour_24)
{
    s_mail.hour_24 = hour_24;
#if CONFIG_MIKA_MESSAGES
    ui_MessagesSettingsScreen_set(s_mail.messages, s_mail.bedtime, hour_24);
#endif
#if CONFIG_MIKA_MOOD
    ui_MessagesSettingsScreen_set_ask_mood(s_mail.ask_mood);
#endif
}
void ui_event_set_messages(bool on)
{
    ui_sim_asked.messages = s_mail.messages = on;
    ui_sim_show_messages_settings(s_mail.hour_24);
}
void ui_event_set_ask_mood(bool on)
{
    ui_sim_asked.ask_mood = s_mail.ask_mood = on;
    ui_sim_show_messages_settings(s_mail.hour_24);
}
void ui_event_set_bedtime(int minute)
{
    ui_sim_asked.bedtime = s_mail.bedtime = minute;
    ui_sim_show_messages_settings(s_mail.hour_24);
}
void ui_event_clear_moods(void) { ui_sim_asked.mood_clears++; }
ui_sim_colours_t ui_sim_colours;
bool ui_event_colours_unlocked(int * days) { *days = ui_sim_colours.days; return !ui_sim_colours.locked; }
void ui_event_set_theme(int hue) { ui_sim_colours.themes++; ui_sim_colours.hue = hue; }

/* The weather, as in the frames of WeatherScreen and the screens that it leads to */
#define WEATHER_READY {.state = UI_WEATHER_READY, .place = "Vancouver", .sky = UI_SKY_RAIN, .text = "Light rain", \
                       .degrees = 9, .age_minutes = 10, .connected = true}
static const ui_city_t VANCOUVERS[] = {
    { "Vancouver", "British Columbia, Canada" },
    { "Vancouver", "Washington, United States" },
    { "Vancouver Island", "British Columbia, Canada" },
};
#define WEATHER {.now = WEATHER_READY, .place = {.automatic = true, .found = "Vancouver"}, .search = UI_CITIES_FOUND, \
                 .cities = VANCOUVERS, .count = 3, .chosen = -1}
ui_sim_weather_t ui_sim_weather = WEATHER;
void ui_sim_weather_reset(void) { ui_sim_weather = (ui_sim_weather_t)WEATHER; }
void ui_event_weather_now(ui_weather_t * weather) { *weather = ui_sim_weather.now; }
void ui_event_weather_watch(bool watching) { ui_sim_weather.watched = watching; }
bool ui_event_fahrenheit(void) { return ui_sim_weather.fahrenheit; }
void ui_event_set_fahrenheit(bool on) { ui_sim_weather.fahrenheit = on; }
void ui_event_weather_place(ui_weather_place_t * place) { *place = ui_sim_weather.place; }
void ui_event_weather_automatic(void) { ui_sim_weather.place.automatic = true; }
void ui_event_city_search(const char * name)
{
    ui_sim_weather.searches++;
    ui_sim_weather.search = UI_CITIES_SEARCHING;
    lv_snprintf(ui_sim_weather.name, sizeof(ui_sim_weather.name), "%s", name);
}
ui_cities_t ui_event_city_state(void) { return ui_sim_weather.search; }
int ui_event_city_count(void) { return ui_sim_weather.count; }
bool ui_event_city(int i, ui_city_t * city)
{
    if(i < 0 || i >= ui_sim_weather.count) return false;
    *city = ui_sim_weather.cities[i];
    return true;
}
bool ui_event_city_choose(int i)
{
    if(!ui_event_city(i, &ui_sim_weather.place.chosen)) return false;
    ui_sim_weather.chosen = i;
    ui_sim_weather.place.automatic = false;
    return true;
}

/* The calendar, as in the frames of CalendarScreen */
ui_calendar_t ui_sim_calendar;
bool ui_sim_calendar_watched;
void ui_sim_calendar_reset(void)
{
    ui_sim_calendar = (ui_calendar_t){
        .state = UI_CALENDAR_READY, .show = UI_EVENT_NEXT, .name = "Physics lab", .start = { 2026, 12, 28, 14, 30 },
        .end = { 2026, 12, 28, 16, 0 }, .minutes = 25, .days_ahead = 14, .connected = true,
    };
}
void ui_event_calendar_now(ui_calendar_t * calendar) { *calendar = ui_sim_calendar; }
void ui_event_calendar_watch(bool watching) { ui_sim_calendar_watched = watching; }

void ui_event_play_pause(void) { ui_sim_asked.plays++; }
void ui_event_previous(void) { ui_sim_asked.previous++; }
void ui_event_next(void) { ui_sim_asked.nexts++; }
void ui_event_set_shuffle(bool shuffle) { ui_sim_asked.shuffles++; ui_sim_asked.shuffle = shuffle; }
void ui_event_set_repeat(ui_repeat_t repeat) { ui_sim_asked.repeats++; ui_sim_asked.repeat = repeat; }
void ui_event_seek(uint32_t seconds) { ui_sim_asked.seeks++; ui_sim_asked.seek = seconds; }
bool ui_event_radio_play(int station)
{
    ui_sim_asked.station_plays++;
    ui_sim_asked.station = station;
    return !ui_sim_asked.station_gone;
}
void ui_event_radio_remove(int station) { ui_sim_asked.station_removes++; ui_sim_asked.station = station; }
void ui_event_test_save(void) {}
void ui_event_test_look(void) {}

/* ---- The albums of CoverFlowScreen ---- */
ui_sim_albums_t ui_sim_albums = {.count = 13, .playing = 2, .played = -1};

/* The covers of the Figma frame, in the first five albums, at the sizes it shows them. They are cut out of its
 * reference: refs/CoverFlowScreen.default.png, at (10,136), (70,136), (125,127), (198,136) and (256,136), in RGB565 */
static uint16_t s_art[4][88 * 88], s_art_middle[105 * 105], s_plain[105 * 105];

static void load_art(void)
{
    char path[1024];
    lv_snprintf(path, sizeof(path), "%s", __FILE__);
    char * name = path + strlen(path);
    while(name > path && name[-1] != '/' && name[-1] != '\\') name--;
    lv_snprintf(name, (uint32_t)(path + sizeof(path) - name), "covers/CoverFlowScreen.bin");
    FILE * file = fopen(path, "rb");
    if(!file || fread(s_art[0], sizeof(s_art[0]), 2, file) != 2 || fread(s_art_middle, sizeof(s_art_middle), 1, file) != 1 ||
       fread(s_art[2], sizeof(s_art[0]), 2, file) != 2) {
        ui_sim_error("Cannot read %s", path);
    }
    if(file) fclose(file);
}

int ui_event_albums(void) { return ui_sim_albums.count; }
uint32_t ui_event_album_id(int album) { return ui_sim_albums.first_id + (uint32_t)album + 1; }
const char * ui_event_album_name(int album)
{
    static char name[32];
    if(album == 2) return "Kingdom of fear";
    lv_snprintf(name, sizeof(name), "Album %d", album);
    return name;
}
const char * ui_event_album_song(int album) { LV_UNUSED(album); return ui_sim_albums.song ? ui_sim_albums.song : "Song title"; }
int ui_event_album_playing(void) { return ui_sim_albums.playing; }

const uint16_t * ui_event_album_cover(int album, int slot, int size)
{
    ui_sim_albums.held[slot][size == 105] = album + 1;
    if(album < 0 || ui_sim_albums.loading) return NULL;
    if(album == 2 && size == 105) return s_art_middle;
    if(album < 5 && album != 2 && size == 88) return s_art[album < 2 ? album : album - 1];
    return s_plain;
}

void ui_event_album_play(int album) { ui_sim_albums.played = album; }
void ui_event_albums_closed(void) { memset(ui_sim_albums.held, 0, sizeof(ui_sim_albums.held)); }

static int s_hue = UI_THEME_ORIGINAL;  /* Of the examples in another colour */

/* ---- The songs of LibraryScreen ----
 * A song's number stays with it: the last of ui_sim_songs.count has count - added, and those added at the top follow.
 * As in the firmware, what changes is seen once the screen has the songs listed again. */
ui_sim_songs_t ui_sim_songs;
static int s_listed_count, s_listed_added;

static uint32_t song_id(int song)
{
    return (uint32_t)(song < s_listed_added ? s_listed_count - song : song - s_listed_added + 1);
}

int ui_event_songs(uint32_t playlist)
{
    ui_sim_songs.listings++;
    ui_sim_songs.listed = playlist;
    s_listed_count = ui_sim_songs.count;
    s_listed_added = ui_sim_songs.added;
    return s_listed_count;
}

bool ui_event_song(int song, ui_song_t * info)
{
    static char title[24];
    if(song < 0 || song >= s_listed_count) return false;
    lv_snprintf(title, sizeof(title), "Song %u", (unsigned)song_id(song));
    info->id = song_id(song);
    info->title = ui_sim_songs.songs ? ui_sim_songs.songs[song].title : title;
    info->artist = ui_sim_songs.songs ? ui_sim_songs.songs[song].artist : "Artist";
    return true;
}

int ui_event_song_position(uint32_t id)
{
    for(int i = 0; i < s_listed_count; i++) {
        if(song_id(i) == id) return i;
    }
    return -1;
}

int ui_event_song_letter(int letter) { return ui_sim_songs.letters ? ui_sim_songs.letters[letter] : -1; }

void ui_event_song_play(uint32_t playlist, uint32_t id)
{
    ui_sim_songs.plays++;
    ui_sim_songs.playlist = playlist;
    ui_sim_songs.id = id;
}

void ui_event_song_play_next(uint32_t id)
{
    ui_sim_songs.nexts++;
    ui_sim_songs.id = id;
}

void ui_event_songs_closed(void) {}

static lv_obj_t * open(const ui_screen_t * screen)
{
    ui_init();
    ui_theme_set(s_hue);
    /* The screens keep these, and most scenarios are from before there was Bluetooth */
    ui_SettingsScreen_set_bluetooth(false);
    ui_QuickSettingsScreen_set_bluetooth(UI_QUICK_BLUETOOTH_NONE);
    ui_NowPlayingScreen_set_headphones(false);
    ui_open_now(screen);
    return lv_scr_act();
}

/* Only the title of each frame. Their references are the Figma frames with the rest painted in the background colour */
static lv_obj_t * title_cover_flow(void) { return open(&ui_CurvedTitleTestScreens[0]); }
static lv_obj_t * title_to_do(void) { return open(&ui_CurvedTitleTestScreens[1]); }
static lv_obj_t * title_mood_intro(void) { return open(&ui_CurvedTitleTestScreens[2]); }
static lv_obj_t * title_mood_picker(void) { return open(&ui_CurvedTitleTestScreens[3]); }
static lv_obj_t * title_messages(void) { return open(&ui_CurvedTitleTestScreens[4]); }
static lv_obj_t * title_relax_start(void) { return open(&ui_CurvedTitleTestScreens[5]); }

static lv_obj_t * welcome(void) { return open(&ui_WelcomeScreen); }

/* Stands in for the album art of the Figma frame, which is not in the repository: an orange disc on black */
static const uint16_t * figma_cover(void)
{
    static uint16_t pixels[UI_NOW_PLAYING_COVER * UI_NOW_PLAYING_COVER];
    for(int y = 0; y < UI_NOW_PLAYING_COVER; y++) {
        for(int x = 0; x < UI_NOW_PLAYING_COVER; x++) {
            const int dx = 2 * x - 63, dy = 2 * y - 66;  /* Twice the distance from the middle of the disc */
            pixels[y * UI_NOW_PLAYING_COVER + x] =
                dx * dx + dy * dy <= 32 * 32 ? lv_color_hex(0xBE6A0C).full : lv_color_black().full;
        }
    }
    return pixels;
}

static const ui_now_playing_t YELLOW = {
    .music = UI_MUSIC_READY, .chosen = true, .title = "Yellow", .artist = "Cold play",
    .playing = true, .position = 84, .seconds = 176,
};

static lv_obj_t * now_playing(ui_now_playing_t now, int battery, ui_wifi_t wifi)
{
    lv_obj_t * screen = open(&ui_NowPlayingScreen);
    ui_NowPlayingScreen_set(&now);
    ui_NowPlayingScreen_set_battery(battery);
    ui_NowPlayingScreen_set_wifi(wifi);
    return screen;
}

/* In Figma. The other states have no frame of their own */
static lv_obj_t * now_playing_playing(void)
{
    ui_now_playing_t now = YELLOW;
    now.cover = figma_cover();
    return now_playing(now, 80, UI_QUICK_WIFI_CONNECTED);
}

static lv_obj_t * now_playing_headphones(void)
{
    lv_obj_t * screen = now_playing_playing();
    ui_NowPlayingScreen_set_headphones(true);
    return screen;
}

static lv_obj_t * now_playing_unread(void)
{
    lv_obj_t * screen = now_playing_playing();
    ui_NowPlayingScreen_set_unread(1);
    return screen;
}

static lv_obj_t * now_playing_mint(void)
{
    s_hue = 155;
    return now_playing_playing();
}

static lv_obj_t * now_playing_paused(void)
{
    ui_now_playing_t now = YELLOW;
    now.playing = false;
    return now_playing(now, 15, UI_QUICK_WIFI_DISCONNECTED);
}

static lv_obj_t * now_playing_nothing(void)
{
    const ui_now_playing_t now = { .music = UI_MUSIC_READY };
    return now_playing(now, 100, UI_QUICK_WIFI_CONNECTED);
}

/* Shuffle and repeat on, texts too long for their places and a song of more than an hour */
static lv_obj_t * now_playing_long(void)
{
    ui_now_playing_t now = YELLOW;
    now.title = "The Great Gig in the Sky (2011 Remastered Version)";
    now.artist = "Godspeed You! Black Emperor";
    now.shuffle = true;
    now.repeat = UI_REPEAT_ONE;
    now.position = 3599;
    now.seconds = 6000;
    return now_playing(now, 0, UI_QUICK_WIFI_NO_INTERNET);
}

static lv_obj_t * now_playing_without(ui_music_t music)
{
    const ui_now_playing_t now = { .music = music };
    return now_playing(now, 60, UI_QUICK_WIFI_FAILED);
}

/* With the mark of a timer: beside the cover, and above the title of a problem */
static lv_obj_t * now_playing_timer(void)
{
    ui_sim_timer_set(UI_TIMER_RUNNING, 600, 384 * 1000);
    return now_playing_playing();
}
static lv_obj_t * now_playing_long_timer(void)
{
    ui_sim_timer_set(UI_TIMER_PAUSED, 86399, 86399 * 1000);
    return now_playing_long();
}
static lv_obj_t * now_playing_no_card_timer(void)
{
    ui_sim_timer_set(UI_TIMER_RUNNING, 600, 384 * 1000);
    return now_playing_without(UI_MUSIC_NO_CARD);
}

static lv_obj_t * now_playing_no_card(void) { return now_playing_without(UI_MUSIC_NO_CARD); }
static lv_obj_t * now_playing_unreadable(void) { return now_playing_without(UI_MUSIC_UNREADABLE); }
static lv_obj_t * now_playing_unreadable_unread(void)
{
    lv_obj_t * screen = now_playing_unreadable();
    ui_NowPlayingScreen_set_unread(10);
    return screen;
}
static lv_obj_t * now_playing_searching(void) { return now_playing_without(UI_MUSIC_SEARCHING); }
static lv_obj_t * now_playing_no_songs(void) { return now_playing_without(UI_MUSIC_NO_SONGS); }

/* ---- The radio on NowPlayingScreen ---- */
static lv_obj_t * now_playing_radio(ui_radio_state_t state, const char * station, const char * song)
{
    lv_obj_t * screen = open(&ui_NowPlayingScreen);
    ui_NowPlayingScreen_set_radio(&(ui_radio_t){ .state = state, .station = station, .song = song });
    ui_NowPlayingScreen_set_battery(80);
    ui_NowPlayingScreen_set_wifi(UI_QUICK_WIFI_CONNECTED);
    return screen;
}

static lv_obj_t * now_playing_live(void) { return now_playing_radio(UI_RADIO_LIVE, "Radio Paradise", "Miles Davis - So What"); }

/* These have no frame of their own */
static lv_obj_t * now_playing_live_headphones(void)
{
    lv_obj_t * screen = now_playing_live();
    ui_NowPlayingScreen_set_headphones(true);
    return screen;
}
static lv_obj_t * now_playing_no_card_headphones(void)
{
    lv_obj_t * screen = now_playing_no_card();
    ui_NowPlayingScreen_set_headphones(true);
    return screen;
}

static lv_obj_t * now_playing_connecting(void)
{
    lv_obj_t * screen = now_playing_radio(UI_RADIO_CONNECTING, "Radio Paradise", "");
    /* So that the picture is taken when the dot in the middle is lit, as in Figma */
    for(int i = 0; i < 70; i++) { lv_tick_inc(10); lv_timer_handler(); }
    return screen;
}

static lv_obj_t * now_playing_stopped(void) { return now_playing_radio(UI_RADIO_STOPPED, "Radio Paradise", ""); }

/* Only the three above are in Figma */
static lv_obj_t * now_playing_live_no_song(void) { return now_playing_radio(UI_RADIO_LIVE, "FIP", ""); }
static lv_obj_t * now_playing_live_long(void)
{
    return now_playing_radio(UI_RADIO_LIVE, "Radio Suisse Classique, the station with a long name",
                             "Orchestre de la Suisse Romande - Symphony No. 9 in D minor, Op. 125");
}

/* With the mark of a timer */
static lv_obj_t * now_playing_live_timer(void)
{
    ui_sim_timer_set(UI_TIMER_RUNNING, 600, 384 * 1000);
    return now_playing_live();
}
static lv_obj_t * now_playing_connecting_timer(void)
{
    ui_sim_timer_set(UI_TIMER_RUNNING, 600, 384 * 1000);
    return now_playing_connecting();
}
static lv_obj_t * now_playing_stopped_timer(void)
{
    ui_sim_timer_set(UI_TIMER_RUNNING, 600, 384 * 1000);
    return now_playing_stopped();
}
static lv_obj_t * now_playing_live_long_timer(void)
{
    ui_sim_timer_set(UI_TIMER_PAUSED, 86399, 86399 * 1000);
    return now_playing_live_long();
}

/* With both marks */
static lv_obj_t * with_unread(lv_obj_t * screen)
{
    ui_NowPlayingScreen_set_unread(10);
    return screen;
}
static lv_obj_t * now_playing_marks(void) { return with_unread(now_playing_timer()); }
static lv_obj_t * now_playing_long_marks(void) { return with_unread(now_playing_long_timer()); }
static lv_obj_t * now_playing_no_card_marks(void) { return with_unread(now_playing_no_card_timer()); }
static lv_obj_t * now_playing_live_marks(void) { return with_unread(now_playing_live_long_timer()); }
static lv_obj_t * now_playing_connecting_marks(void) { return with_unread(now_playing_connecting_timer()); }
static lv_obj_t * now_playing_stopped_marks(void) { return with_unread(now_playing_stopped_timer()); }

static lv_obj_t * cover_flow(int count, int playing, bool loading)
{
    load_art();
    ui_sim_albums.count = count;
    ui_sim_albums.playing = playing;
    ui_sim_albums.loading = loading;
    return open(&ui_CoverFlowScreen);
}

/* In Figma. The other states have no frame of their own */
static lv_obj_t * cover_flow_default(void) { return cover_flow(13, 2, false); }
static lv_obj_t * cover_flow_loading(void) { return cover_flow(13, 2, true); }
static lv_obj_t * cover_flow_first(void) { return cover_flow(13, 0, false); }
static lv_obj_t * cover_flow_last(void) { return cover_flow(13, 12, false); }
static lv_obj_t * cover_flow_none(void) { return cover_flow(0, -1, false); }
static lv_obj_t * cover_flow_long_name(void)
{
    lv_obj_t * screen = cover_flow(13, 2, false);
    ui_sim_albums.song = "A song with a very long name that does not fit";
    ui_CoverFlowScreen_update_song();
    return screen;
}

static lv_obj_t * clock_screen(void)
{
    lv_obj_t * screen = open(&ui_ClockScreen);
    ui_ClockScreen_set_time(15, 42);
    return screen;
}

static lv_obj_t * clock_event(void)
{
    lv_obj_t * screen = clock_screen();
    ui_sim_calendar_reset();
    ui_ClockScreen_set_event(&ui_sim_calendar);
    return screen;
}
/* These have no frame of their own */
static lv_obj_t * clock_event_long(void)
{
    lv_obj_t * screen = clock_screen();
    ui_sim_calendar_reset();
    ui_sim_calendar.start.hour = 12;
    lv_snprintf(ui_sim_calendar.name, sizeof(ui_sim_calendar.name), "Design review with the whole robotics team");
    ui_ClockScreen_set_event(&ui_sim_calendar);
    return screen;
}
static lv_obj_t * clock_event_whole_day(void)
{
    lv_obj_t * screen = clock_screen();
    ui_sim_calendar_reset();
    ui_sim_calendar.show = UI_EVENT_WHOLE_DAY;
    ui_ClockScreen_set_event(&ui_sim_calendar);
    return screen;
}

/* Below an overlay, so that the layers of a real screen are not compared with the overlay's */
static void create_nothing(lv_obj_t * screen) { (void)screen; }
static const ui_screen_t EMPTY = { .name = "Empty", .create = create_nothing };

static lv_obj_t * quick_settings(void)
{
    lv_obj_t * screen = open(&EMPTY);  /* Or the layers of the screen below would be compared too */
    ui_open_now(&ui_QuickSettingsScreen);
    return screen;
}

static lv_obj_t * quick_state(int volume, bool muted, int brightness, ui_wifi_t wifi)
{
    lv_obj_t * screen = quick_settings();
    ui_QuickSettingsScreen_set_volume(volume, muted);
    ui_QuickSettingsScreen_set_brightness(brightness);
    ui_QuickSettingsScreen_set_wifi(wifi);
    return screen;
}

static lv_obj_t * quick_muted(void) { return quick_state(70, true, 100, UI_QUICK_WIFI_DISCONNECTED); }
static lv_obj_t * quick_lowest(void) { return quick_state(0, false, 5, UI_QUICK_WIFI_CONNECTED); }
static lv_obj_t * quick_highest(void) { return quick_state(100, false, 100, UI_QUICK_WIFI_CONNECTED); }
static lv_obj_t * quick_connecting(void) { return quick_state(50, false, 53, UI_QUICK_WIFI_CONNECTING); }
static lv_obj_t * quick_no_internet(void) { return quick_state(50, false, 53, UI_QUICK_WIFI_NO_INTERNET); }
static lv_obj_t * quick_failed(void) { return quick_state(50, false, 53, UI_QUICK_WIFI_FAILED); }

static lv_obj_t * quick_bluetooth_state(ui_quick_bluetooth_t bluetooth)
{
    lv_obj_t * screen = quick_settings();
    ui_QuickSettingsScreen_set_bluetooth(bluetooth);
    return screen;
}

static lv_obj_t * quick_bluetooth(void) { return quick_bluetooth_state(UI_QUICK_BLUETOOTH_ON); }
static lv_obj_t * quick_headphones(void) { return quick_bluetooth_state(UI_QUICK_BLUETOOTH_CONNECTED); }
/* These have no frame of their own */
static lv_obj_t * quick_bluetooth_off(void) { return quick_bluetooth_state(UI_QUICK_BLUETOOTH_OFF); }
static lv_obj_t * quick_bluetooth_failed(void) { return quick_bluetooth_state(UI_QUICK_BLUETOOTH_FAILED); }

static lv_obj_t * keyboard(const char * prompt, const char * text, bool password)
{
    lv_obj_t * screen = open(&EMPTY);
    ui_KeyboardScreen_open(&(ui_keyboard_t){ .prompt = prompt, .text = text, .max_length = 63, .password = password });
    return screen;
}

/* A pretend finger, to press keys with */
static lv_indev_data_t s_finger;

static void read_finger(lv_indev_drv_t * drv, lv_indev_data_t * data)
{
    (void)drv;
    *data = s_finger;
}

static void touch(int x, int y, lv_indev_state_t state)
{
    static lv_indev_drv_t driver;
    if(!driver.read_cb) {
        lv_indev_drv_init(&driver);
        driver.type = LV_INDEV_TYPE_POINTER;
        driver.read_cb = read_finger;
        lv_indev_drv_register(&driver);
        /* Let the keyboard finish sliding in */
        for(int i = 0; i < 50; i++) { lv_tick_inc(10); lv_timer_handler(); }
    }
    s_finger.point.x = (lv_coord_t)x;
    s_finger.point.y = (lv_coord_t)y;
    s_finger.state = state;
    for(int i = 0; i < 5; i++) { lv_tick_inc(10); lv_timer_handler(); }
}

static void tap(int x, int y)
{
    touch(x, y, LV_INDEV_STATE_PRESSED);
    touch(x, y, LV_INDEV_STATE_RELEASED);
}

#define TAP_SHIFT()   tap(48, 248)
#define TAP_PAGE()    tap(120, 308)
#define TAP_SHOW()    tap(272, 43)

/* In Figma. The other states have no frame of their own */
static lv_obj_t * keyboard_default(void) { return keyboard(NULL, NULL, false); }

static lv_obj_t * keyboard_letters(void) { return keyboard("New to-do", "Water the plants", false); }

static lv_obj_t * keyboard_capitals_locked(void)
{
    lv_obj_t * screen = keyboard("New to-do", "Water the plants", false);
    TAP_SHIFT();
    TAP_SHIFT();
    return screen;
}

static lv_obj_t * keyboard_digits(void)
{
    lv_obj_t * screen = keyboard("New to-do", "Water the plants", false);
    TAP_PAGE();
    return screen;
}

static lv_obj_t * keyboard_symbols(void)
{
    lv_obj_t * screen = keyboard_digits();
    TAP_SHIFT();
    return screen;
}

static lv_obj_t * keyboard_password_hidden(void) { return keyboard("Password for Home Wi-Fi", "Blue7!kite_42#mQ", true); }

static lv_obj_t * keyboard_password_shown(void)
{
    lv_obj_t * screen = keyboard_password_hidden();
    TAP_SHOW();
    return screen;
}

static const char LONG_PASSWORD[] = "This password has 63 characters, which is the most Wi-Fi allows";

static lv_obj_t * keyboard_long_hidden(void) { return keyboard("Password for a network with a very long name", LONG_PASSWORD, true); }

static lv_obj_t * keyboard_long_shown(void)
{
    lv_obj_t * screen = keyboard_long_hidden();
    TAP_SHOW();
    return screen;
}

/* With the finger still down */
static lv_obj_t * keyboard_pressed(void)
{
    lv_obj_t * screen = keyboard_password_hidden();
    touch(32, 130, LV_INDEV_STATE_PRESSED);
    return screen;
}

static lv_obj_t * keyboard_test(void) { return open(&ui_KeyboardTestScreen); }

static lv_obj_t * message(const char * title, const char * text, const char * button, const char * cancel)
{
    lv_obj_t * screen = open(&EMPTY);
    ui_MessageDialog_open(&(ui_message_t){ .title = title, .text = text, .button = button, .cancel = cancel });
    return screen;
}

/* In Figma. The other states have no frame of their own */
static lv_obj_t * message_error(void)
{
    return message("No SD card", "Put in a card to play music. The radio, alarms and to-dos still work.", "OK", NULL);
}

static lv_obj_t * message_confirm(void)
{
    return message("Factory reset?", "This erases your settings, Wi-Fi, alarms and to-dos. Music on the SD card stays.",
                   "Erase", "Cancel");
}

static lv_obj_t * message_clear_moods(void)
{
    return message("Clear moods?", "This erases every mood you have saved. I cannot bring them back.", "Clear", "Cancel");
}

static lv_obj_t * message_forget_network(void)
{
    return message("Forget network?", "I will forget the password of Home Wi-Fi.", "Forget", "Cancel");
}

static lv_obj_t * message_forget_headphones(void)
{
    return message("Forget headphones?", "You will have to pair\nWH-1000XM4 again.", "Forget", "Cancel");
}

static lv_obj_t * message_reset_failed(void)
{
    return message("Reset not finished", "Your settings are erased, but maybe not your alarms and to-dos. Please try again.", "OK", NULL);
}

static lv_obj_t * message_short(void) { return message("Can't play", "Yellow", NULL, NULL); }

static lv_obj_t * message_four_lines(void)
{
    return message("Can't play this song", "The file is damaged or has a format that this speaker does not know. The next song plays now.",
                   NULL, NULL);
}

static lv_obj_t * message_too_long(void)
{
    return message("A title that is much too long for one line",
                   "Café del Mar – Ångström über Zürich, with a name so long that even four lines are not enough to show "
                   "all of it, because somebody put the whole story of the album in the file name",
                   "Understood, thanks", "Not now, maybe later");
}

/* ---- Settings ---- */
static lv_obj_t * settings(void) { return open(&ui_SettingsScreen); }

/* The rows of the design, whose frames do not all have the pages that were added last */
static lv_obj_t * design_settings(bool bluetooth, bool messages, lv_coord_t scroll)
{
    static const ui_settings_page_t PAGES[] = {
        { "Wi-Fi",   "WifiRow",    &ui_img_wifi,    &EMPTY },
        { "Bluetooth", "BluetoothRow", &ui_img_bluetooth, &EMPTY },
        { "Display", "DisplayRow", &ui_img_display, &EMPTY },
        { "Sound",   "SoundRow",   &ui_img_sound,   &EMPTY },
        { "Clock",   "ClockRow",   &ui_img_clock,   &EMPTY },
        { "Messages", "MessagesRow", &ui_img_messages, &EMPTY },
        { "Storage", "StorageRow", &ui_img_storage, &EMPTY },
        { "About",   "AboutRow",   &ui_img_about,   &EMPTY },
    };
    static ui_settings_page_t shown[8];
    size_t count = 0;
    for(int i = 0; i < 8; i++) if((i != 1 || bluetooth) && (i != 5 || messages)) shown[count++] = PAGES[i];
    ui_SettingsScreen_use_pages(shown, count);
    lv_obj_t * screen = open(&ui_SettingsScreen);
    ui_SettingsScreen_use_pages(NULL, 0);
    ui_SettingsList_scroll_to(lv_obj_get_child(screen, 0), scroll);
    return screen;
}

static lv_obj_t * settings_top(void) { return design_settings(false, false, 0); }
static lv_obj_t * settings_scrolled(void) { return design_settings(false, false, 64); }
static lv_obj_t * settings_end(void) { return design_settings(false, true, LV_COORD_MAX); }
static lv_obj_t * settings_bluetooth(void) { return design_settings(true, false, 0); }

static lv_obj_t * settings_pressed(void)
{
    lv_obj_t * screen = settings();
    touch(180, 84, LV_INDEV_STATE_PRESSED);
    return screen;
}

static lv_obj_t * display_settings(int brightness, int dim_after, int off_after)
{
    lv_obj_t * screen = open(&ui_DisplaySettingsScreen);
    ui_DisplaySettingsScreen_set_brightness(brightness);
    ui_DisplaySettingsScreen_set_times(dim_after, off_after);
    return screen;
}

static lv_obj_t * settings_display(void) { return display_settings(70, 20, 300); }
static lv_obj_t * display_lowest(void) { return display_settings(5, 10, 60); }
static lv_obj_t * display_highest(void) { return display_settings(100, 300, 3600); }

static lv_obj_t * dim_after(void)
{
    lv_obj_t * screen = open(&ui_DimAfterScreen);
    ui_DisplaySettingsScreen_set_times(20, 300);
    return screen;
}

static lv_obj_t * turn_off_after(void)
{
    lv_obj_t * screen = open(&ui_TurnOffAfterScreen);
    ui_DisplaySettingsScreen_set_times(20, 300);
    return screen;
}

/* The present choice is the last one, and there are fewer because it dims late */
static lv_obj_t * turn_off_after_end(void)
{
    lv_obj_t * screen = open(&ui_TurnOffAfterScreen);
    ui_DisplaySettingsScreen_set_times(60, 3600);
    return screen;
}

/* The sound page has no frame */
static lv_obj_t * sound_settings(int bass, int mid, int treble, int limit, lv_coord_t scroll)
{
    lv_obj_t * screen = open(&ui_SoundSettingsScreen);
    ui_SoundSettingsScreen_set_tone(bass, mid, treble);
    ui_SoundSettingsScreen_set_volume_limit(limit);
    ui_SettingsList_scroll_to(lv_obj_get_child(screen, 0), scroll);
    return screen;
}

static lv_obj_t * sound_top(void) { return sound_settings(0, 0, 0, 100, 0); }
static lv_obj_t * sound_changed(void) { return sound_settings(6, -6, 2, 100, 0); }
static lv_obj_t * sound_treble(void) { return sound_settings(0, 0, -3, 100, 240); }
static lv_obj_t * sound_end(void) { return sound_settings(0, 0, 0, 20, LV_COORD_MAX); }

static lv_obj_t * storage(const ui_storage_t * storage)
{
    lv_obj_t * screen = open(&ui_StorageScreen);
    if(storage) ui_StorageScreen_set(storage);
    return screen;
}

static lv_obj_t * storage_measuring(void) { return storage(NULL); }

static lv_obj_t * storage_card(void)
{
    return storage(&(ui_storage_t){ .card = UI_CARD_READY, .card_used_kb = 12897485, .card_free_kb = 18245222,
                                    .internal_ready = true, .internal_used_kb = 36, .internal_free_kb = 476 });
}

static lv_obj_t * storage_no_card(void)
{
    return storage(&(ui_storage_t){ .card = UI_CARD_NONE, .internal_ready = true, .internal_used_kb = 36, .internal_free_kb = 476 });
}

static lv_obj_t * storage_nothing(void) { return storage(&(ui_storage_t){ .card = UI_CARD_UNREADABLE }); }

static lv_obj_t * about(const char * version, int battery)
{
    lv_obj_t * screen = open(&ui_AboutScreen);
    ui_AboutScreen_set_version(version);
    ui_AboutScreen_set_battery(battery);
    return screen;
}

static lv_obj_t * settings_about(void) { return about("1.0.0", 80); }
static lv_obj_t * about_unknown(void) { return about("v1.0.0-12-g4c70e28-dirty", -1); }

static lv_obj_t * licences(void) { return open(&ui_LicencesScreen); }

static lv_obj_t * licences_end(void)
{
    lv_obj_t * screen = open(&ui_LicencesScreen);
    ui_SettingsList_scroll_to(lv_obj_get_child(screen, 0), LV_COORD_MAX);
    return screen;
}

static lv_obj_t * licence(void) { return open(&ui_LicenceScreen); }

static lv_obj_t * licence_end(void)
{
    lv_obj_t * screen = open(&ui_LicenceScreen);
    for(int i = 0; i < 2000; i++) {
        lv_obj_scroll_by_bounded(lv_obj_get_child(screen, 0), 0, -50, LV_ANIM_OFF);
        lv_obj_update_layout(screen);
    }
    return screen;
}

static lv_obj_t * settings_test(void)
{
    lv_obj_t * screen = open(&ui_SettingsTestScreen);
    ui_SettingsTestScreen_set(true, false);
    return screen;
}

/* Only 3 is in Figma */
static lv_obj_t * alarm_hour(int hour)
{
    ui_init();
    ui_AlarmHourScreen_open(hour, NULL);
    for(int i = 0; i < 50; i++) { lv_tick_inc(10); lv_timer_handler(); }  /* Let it finish sliding in */
    return lv_scr_act();
}

static lv_obj_t * alarm_hour_default(void) { return alarm_hour(3); }
static lv_obj_t * alarm_hour_two_digits(void) { return alarm_hour(11); }
static lv_obj_t * alarm_hour_wrapped(void) { return alarm_hour(12); }

static lv_obj_t * alarm_hour_dragging(void)
{
    lv_obj_t * screen = alarm_hour(10);
    touch(250, 180, LV_INDEV_STATE_PRESSED);
    touch(230, 180, LV_INDEV_STATE_PRESSED);
    touch(212, 180, LV_INDEV_STATE_PRESSED);
    return screen;
}

/* Only 3:03 is in Figma */
static lv_obj_t * alarm_minute(int hour, int minute)
{
    ui_init();
    ui_AlarmTime_open(hour, minute, NULL);
    ui_AlarmHourScreen.swipe(LV_DIR_LEFT);  /* On to the minute */
    for(int i = 0; i < 50; i++) { lv_tick_inc(10); lv_timer_handler(); }  /* Let it finish sliding in */
    return lv_scr_act();
}

static lv_obj_t * alarm_minute_default(void) { return alarm_minute(3, 3); }
static lv_obj_t * alarm_minute_wide(void) { return alarm_minute(12, 42); }
static lv_obj_t * alarm_minute_wrapped(void) { return alarm_minute(10, 0); }

/* ---- Time zone ---- */
enum { NORTH_AMERICA_REGION = 0, ASIA_REGION = 4, KOLKATA = 7 };

static lv_obj_t * timezone_regions(void) { return open(&ui_TimezoneScreen); }

static lv_obj_t * timezone_regions_by_hand(void)
{
    ui_sim_zone_choose(ASIA_REGION, KOLKATA);
    return open(&ui_TimezoneScreen);
}

static lv_obj_t * timezone_cities_of(int region)
{
    ui_init();
    ui_TimezoneCitiesScreen_open(region);
    for(int i = 0; i < 50; i++) { lv_tick_inc(10); lv_timer_handler(); }  /* Let it finish sliding in */
    return lv_scr_act();
}

static lv_obj_t * timezone_cities(void) { return timezone_cities_of(ASIA_REGION); }

static lv_obj_t * timezone_cities_chosen(void)
{
    ui_sim_zone_choose(ASIA_REGION, KOLKATA);
    return timezone_cities_of(ASIA_REGION);
}

static lv_obj_t * timezone_cities_long_title(void) { return timezone_cities_of(NORTH_AMERICA_REGION); }

static lv_obj_t * timezone_names_too_long(void)
{
    ui_sim_zone_cities = 8;
    ui_sim_zone_choose(ASIA_REGION, 1);
    return timezone_cities_of(ASIA_REGION);
}

/* ---- The Clock page of settings, and setting the clock by hand ---- */
static lv_obj_t * finish_sliding(void)
{
    for(int i = 0; i < 50; i++) { lv_tick_inc(10); lv_timer_handler(); }
    return lv_scr_act();
}

static lv_obj_t * clock_settings(bool hour_24, bool unknown)
{
    ui_sim_clock_unknown = unknown;
    ui_init();
    ui_ClockSettingsScreen_set_24_hour(hour_24);
    ui_open_now(&ui_ClockSettingsScreen);
    return lv_scr_act();
}

static lv_obj_t * clock_default(void) { return clock_settings(false, false); }
static lv_obj_t * clock_24_hour(void) { return clock_settings(true, false); }
static lv_obj_t * clock_unknown(void) { return clock_settings(false, true); }

static lv_obj_t * clock_city(void)
{
    ui_sim_zone_choose(ASIA_REGION, KOLKATA);
    return clock_settings(false, false);
}

static lv_obj_t * clock_long_city(void)
{
    ui_sim_zone_cities = 8;
    ui_sim_zone_choose(ASIA_REGION, 1);
    return clock_settings(false, false);
}

static lv_obj_t * am_pm(int marked)
{
    ui_init();
    ui_AmPm_open(2, 41, marked, NULL);
    return finish_sliding();
}

static lv_obj_t * am_pm_default(void) { return am_pm(1); }
static lv_obj_t * am_pm_morning(void) { return am_pm(0); }
static lv_obj_t * am_pm_neither(void) { return am_pm(-1); }

/* step is 0 for the year, 1 for the month, 2 for the day */
static lv_obj_t * date_step(int year, int month, int day, int step, int first_year)
{
    ui_DateScreens_use_first_year(first_year);
    ui_init();
    ui_Date_open(year, month, day, NULL);
    if(step > 0) ui_DateYearScreen.swipe(LV_DIR_LEFT);
    if(step > 1) ui_DateMonthScreen.swipe(LV_DIR_LEFT);
    return finish_sliding();
}

/* Figma shows 2025 left of 2026, which cannot be chosen */
static lv_obj_t * date_year_default(void) { return date_step(2026, 12, 26, 0, 2025); }
static lv_obj_t * date_year_first(void) { return date_step(2026, 12, 26, 0, 0); }
static lv_obj_t * date_month_default(void) { return date_step(2026, 12, 26, 1, 0); }
static lv_obj_t * date_day_default(void) { return date_step(2026, 12, 26, 2, 0); }
static lv_obj_t * date_day_leap(void) { return date_step(2028, 2, 29, 2, 0); }
static lv_obj_t * date_day_february(void) { return date_step(2027, 2, 31, 2, 0); }

static lv_obj_t * wifi(ui_wifi_state_t state, const char * name)
{
    ui_init();
    ui_WifiStatusScreen_set(state, name);
    ui_open_now(&ui_WifiStatusScreen);
    return lv_scr_act();
}

static lv_obj_t * wifi_connecting(void)
{
    lv_obj_t * screen = wifi(UI_WIFI_CONNECTING, "Home Wi-Fi");
    /* So that the picture is taken when the signal is at its first level again, as in Figma */
    for(int i = 0; i < 40; i++) { lv_tick_inc(10); lv_timer_handler(); }
    return screen;
}

static lv_obj_t * wifi_connected(void) { return wifi(UI_WIFI_CONNECTED, "Home Wi-Fi"); }
static lv_obj_t * wifi_failed(void) { return wifi(UI_WIFI_WRONG_PASSWORD, "Home Wi-Fi"); }

/* Only the three above are in Figma */
static lv_obj_t * wifi_not_found(void) { return wifi(UI_WIFI_NOT_FOUND, "Home Wi-Fi"); }
static lv_obj_t * wifi_no_internet(void) { return wifi(UI_WIFI_NO_INTERNET, "Home Wi-Fi"); }
static lv_obj_t * wifi_long_name(void) { return wifi(UI_WIFI_NO_INTERNET, "The Wonderful WiFi of the Wizard"); }

/* Only 3:42 in the morning on no day is in Figma, which shows neither AM nor PM as chosen */
static lv_obj_t * alarm_repeat(int hour, int minute, uint8_t days, bool hour_24)
{
    ui_init();
    ui_AlarmRepeatScreen_set_24_hour(hour_24);
    ui_Alarm_open(&(ui_alarm_t){ .hour = hour, .minute = minute, .days = days }, NULL);
    ui_AlarmHourScreen.swipe(LV_DIR_LEFT);    /* On to the minute */
    ui_AlarmMinuteScreen.swipe(LV_DIR_LEFT);  /* And on to the days */
    for(int i = 0; i < 50; i++) { lv_tick_inc(10); lv_timer_handler(); }  /* Let it finish sliding in */
    return lv_scr_act();
}

static lv_obj_t * alarm_repeat_default(void) { return alarm_repeat(3, 42, 0, false); }
static lv_obj_t * alarm_repeat_afternoon(void) { return alarm_repeat(22, 5, UI_ALARM_DAY(0) | UI_ALARM_DAY(2) | UI_ALARM_DAY(6), false); }
static lv_obj_t * alarm_repeat_every_day(void) { return alarm_repeat(12, 0, 0x7F, false); }
static lv_obj_t * alarm_repeat_24_hour(void) { return alarm_repeat(15, 30, UI_ALARM_DAY(4), true); }

static lv_obj_t * low_battery(int percent, bool shutting_down)
{
    lv_obj_t * screen = open(&EMPTY);
    ui_LowBatteryScreen_open(percent, shutting_down, NULL);
    return screen;
}

static lv_obj_t * low_battery_warning(void) { return low_battery(10, false); }
static lv_obj_t * low_battery_shutting_down(void) { return low_battery(3, true); }
/* Only 10 and 3 percent are in Figma */
static lv_obj_t * low_battery_first_warning(void) { return low_battery(20, false); }
static lv_obj_t * low_battery_empty(void) { return low_battery(0, true); }

/* ---- ToDoScreen ----
 * The first is in Figma, with its six lines unticked. It has no frames for the other states */
static lv_obj_t * todo(const char * const * texts, int count, bool ticked)
{
    ui_todo_t items[UI_TODO_MAX];
    for(int i = 0; i < count; i++) items[i] = (ui_todo_t){ .id = (uint32_t)i + 1, .text = texts[i], .ticked = ticked };
    lv_obj_t * screen = open(&ui_ToDoScreen);
    ui_ToDoScreen_set(items, count);
    return screen;
}

static const char * const DAILY[] = {
    "Make bed", "Brush teeth", "Walk Benji", "Do Duolingo", "Feed Cinnamon", "Read 2 chapters",
};

static lv_obj_t * todo_default(void) { return todo(DAILY, 6, false); }
static lv_obj_t * todo_finished(void) { return todo(DAILY, 6, true); }
static lv_obj_t * todo_empty(void) { return todo(NULL, 0, false); }

static const char * const TWENTY[UI_TODO_MAX] = {
    "Make bed", "Water the plants on the balcony and hall", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW",
    "Brush teeth", "Walk Benji", "Do Duolingo", "Feed Cinnamon", "Read 2 chapters", "Stretch", "Take vitamins",
    "Practise piano", "Call grandma", "Empty the dishwasher", "Pack lunch", "Tidy the desk", "Floss", "Meditate",
    "Charge the phone", "Lay out clothes", "Lights out at ten",
};

static lv_obj_t * todo_long(void) { return todo(TWENTY, UI_TODO_MAX, false); }

static lv_obj_t * todo_long_end(void)
{
    lv_obj_t * screen = todo(TWENTY, UI_TODO_MAX, true);
    lv_obj_scroll_to_y(lv_obj_get_child(screen, 1), (UI_TODO_MAX - 6) * 32, LV_ANIM_OFF);
    return screen;
}

/* ---- AppMenuScreen ---- */
static lv_obj_t * menu_page_1(void) { return open(&ui_AppMenuScreen); }
static lv_obj_t * menu_page_2(void) { return open(&ui_AppMenuPage2); }
/* The frames of the next two are from before there was an entry for the weather */
static lv_obj_t * menu_before_weather(void)
{
    ui_AppMenu_set_entries(NULL, 13);
    lv_obj_t * screen = menu_page_2();
    ui_AppMenu_set_entries(NULL, 0);
    return screen;
}
static lv_obj_t * menu_unread(void)
{
    lv_obj_t * screen = menu_before_weather();
    ui_AppMenu_set_unread(1);
    return screen;
}
static lv_obj_t * menu_rose(void)
{
    s_hue = 338;
    return menu_before_weather();
}

/* ---- MessagesScreen ---- */
static lv_obj_t * messages(const ui_mail_t * mails, int count)
{
    lv_obj_t * screen = open(&ui_MessagesScreen);
    ui_MessagesScreen_set(mails, count);
    return screen;
}

/* The words of the frame, which are older than those of the device */
static lv_obj_t * messages_messages(void)
{
    return messages((const ui_mail_t[]){
        { 2, "Congrats you have done all your to do list tasks every day this week you can now change the color of ... "
             "great job. :D", false, false },
        { 1, "It is 8:30 you should get ready so you can have a productive day tomorrow. :)", false, false },
    }, 2);
}

static lv_obj_t * messages_empty(void) { return messages(NULL, 0); }

static const char * bedtime_text(void)
{
    static char text[128];
    lv_snprintf(text, sizeof(text), UI_MESSAGE_BEDTIME, "8:30");
    return text;
}

static lv_obj_t * messages_unread(void)
{
    return messages((const ui_mail_t[]){
        { 2, UI_MESSAGE_COLOURS, true, true }, { 1, bedtime_text(), false, false },
    }, 2);
}

/* Every message there is, all new, and most a second time. Only the ones above are in Figma */
static lv_obj_t * messages_most(int scroll)
{
    lv_obj_t * screen = messages((const ui_mail_t[UI_MAILS_MAX]){
        { 10, UI_MESSAGE_TODO_DONE, true, false }, { 9, bedtime_text(), true, false },
        { 8, UI_MESSAGE_THURSDAY, true, false }, { 7, UI_MESSAGE_SEVEN_AGAIN, true, false },
        { 6, UI_MESSAGE_COLOURS, true, true }, { 5, UI_MESSAGE_SEVEN_AGAIN, true, false },
        { 4, bedtime_text(), true, false }, { 3, UI_MESSAGE_THURSDAY, true, false },
        { 2, UI_MESSAGE_COLOURS, true, true }, { 1, UI_MESSAGE_TODO_DONE, true, false },
    }, UI_MAILS_MAX);
    lv_obj_scroll_by_bounded(lv_obj_get_child(screen, 0), 0, (lv_coord_t)-scroll, LV_ANIM_OFF);
    return screen;
}

static lv_obj_t * messages_most_top(void) { return messages_most(0); }
static lv_obj_t * messages_most_middle(void) { return messages_most(280); }
static lv_obj_t * messages_most_end(void) { return messages_most(5000); }
static lv_obj_t * messages_one(void)
{
    return messages((const ui_mail_t[]){{ 1, UI_MESSAGE_TODO_DONE, false, false }}, 1);
}

static lv_obj_t * messages_settings(bool hour_24)
{
    lv_obj_t * screen = open(&ui_MessagesSettingsScreen);
    ui_sim_show_messages_settings(hour_24);
    return screen;
}

static lv_obj_t * messages_settings_default(void) { return messages_settings(false); }

static lv_obj_t * messages_settings_off(void)
{
    ui_event_set_messages(false);
    ui_event_set_ask_mood(false);
    return messages_settings(true);
}

/* ---- MoodIntroScreen ---- */
static lv_obj_t * mood_intro(void) { return open(&ui_MoodIntroScreen); }
static lv_obj_t * mood_asked(void) { return open(&ui_MoodAskedScreen); }

static lv_obj_t * mood_from_menu(void)
{
    lv_obj_t * screen = open(&ui_MoodIntroScreen);
    ui_MoodIntroScreen_set_history(true);
    return screen;
}

/* ---- MoodPickerScreen ---- */
static lv_obj_t * mood_picker(bool date_known, ui_mood_t today)
{
    lv_obj_t * screen = open(&ui_MoodPickerScreen);
    ui_MoodPickerScreen_set_today(date_known, today);
    return screen;
}

static lv_obj_t * mood_saved(int face_x)
{
    lv_obj_t * screen = mood_picker(true, UI_MOOD_NONE);
    tap(face_x, 165);
    return screen;
}

static lv_obj_t * mood_default(void) { return mood_picker(true, UI_MOOD_NONE); }
static lv_obj_t * mood_change(void) { return mood_picker(true, UI_MOOD_NEUTRAL); }
static lv_obj_t * mood_no_date(void) { return mood_picker(false, UI_MOOD_NONE); }
static lv_obj_t * mood_saved_sad(void) { return mood_saved(84); }
static lv_obj_t * mood_saved_neutral(void) { return mood_saved(180); }
static lv_obj_t * mood_saved_happy(void) { return mood_saved(276); }
static lv_obj_t * mood_amber(void)
{
    s_hue = 38;
    return mood_saved_neutral();
}

/* ---- MoodChartScreen ---- */
#define SAD     UI_MOOD_SAD
#define NEUTRAL UI_MOOD_NEUTRAL
#define HAPPY   UI_MOOD_HAPPY

static lv_obj_t * mood_chart(ui_mood_week_t week)
{
    ui_sim_weeks[0] = week;
    ui_sim_week_count = 1;
    return open(&ui_MoodChartScreen);
}

static lv_obj_t * mood_chart_full(void)
{
    return mood_chart((ui_mood_week_t){ .moods = { SAD, NEUTRAL, HAPPY, NEUTRAL, HAPPY, HAPPY, SAD }, .days = 7, .present = true });
}

static lv_obj_t * mood_chart_partly(void)
{
    return mood_chart((ui_mood_week_t){ .moods = { HAPPY, NEUTRAL }, .days = 4, .present = true, .earlier = true });
}

static lv_obj_t * mood_chart_earlier(void)
{
    return mood_chart((ui_mood_week_t){ .moods = { NEUTRAL, UI_MOOD_NONE, HAPPY, HAPPY, HAPPY, UI_MOOD_NONE, SAD }, .days = 7,
                                        .earlier = true, .first = { 12, 14 }, .last = { 12, 20 } });
}

/* Not in Figma: every ring, the widest dates, and today on the last line, above the button */
static lv_obj_t * mood_chart_missed(void)
{
    return mood_chart((ui_mood_week_t){ .days = 7, .earlier = true, .first = { 11, 30 }, .last = { 12, 6 } });
}

static lv_obj_t * mood_chart_sunday(void)
{
    return mood_chart((ui_mood_week_t){ .days = 7, .present = true, .earlier = true });
}

static lv_obj_t * mood_chart_nothing(void)
{
    ui_sim_week_count = 0;
    return open(&ui_MoodChartScreen);
}
#undef SAD
#undef NEUTRAL
#undef HAPPY

/* ---- ColorPickerScreen ---- */
static lv_obj_t * colours_opened(void) { return open(&ui_ColorPickerScreen); }

static lv_obj_t * colours_choosing_at(int x, int y)
{
    lv_obj_t * screen = colours_opened();
    touch(x, y, LV_INDEV_STATE_PRESSED);
    touch(x, y, LV_INDEV_STATE_RELEASED);
    return screen;
}

static lv_obj_t * colours_choosing(void) { return colours_choosing_at(44, 118); }
static lv_obj_t * colours_choosing_yellow(void) { return colours_choosing_at(250, 20); }
static lv_obj_t * colours_choosing_edge(void) { return colours_choosing_at(359, 213); }

static lv_obj_t * colours_locked(void)
{
    ui_sim_colours.locked = true;
    ui_sim_colours.days = 3;
    return open(&ui_ColorPickerScreen);
}

/* ---- PlaylistsScreen ----
 * The first is in Figma, with its three names */
static const ui_playlist_t THREE[] = {
    { 0, "Original" }, { 1, "I don\xE2\x80\x99t know what to call this" }, { 2, "French" },
};

static lv_obj_t * playlists(const ui_playlist_t * list, uint32_t count, bool scanning)
{
    lv_obj_t * screen = open(&ui_PlaylistsScreen);
    ui_PlaylistsScreen_set(list, count, scanning);
    return screen;
}

static lv_obj_t * playlists_default(void) { return playlists(THREE, 3, false); }

static lv_obj_t * playlists_marked(void)
{
    lv_obj_t * screen = playlists(THREE, 3, false);
    ui_PlaylistsScreen_set_playing(2);
    return screen;
}

static const ui_playlist_t LONG_NAMES[] = {
    { 0, "All songs" },
    { 1, "The very best of the quietest summer evenings by the sea, remastered and extended" },
    { 2, "Supercalifragilisticexpialidociousandthensomemorewithoutanyspaces" },
    { 3, "\xC3\x89t\xC3\xA9 \xC3\xA0 Montr\xC3\xA9" "al, les chansons qu\xE2\x80\x99on aime" },
};

static lv_obj_t * playlists_long(void) { return playlists(LONG_NAMES, 4, false); }

static lv_obj_t * playlists_long_end(void)
{
    lv_obj_t * screen = playlists(LONG_NAMES, 4, false);
    lv_obj_scroll_to_y(lv_obj_get_child(screen, 0), 128, LV_ANIM_OFF);
    return screen;
}

static const ui_playlist_t SIX[] = {
    { 0, "All songs" }, { 1, "Ambient" }, { 2, "Film music" }, { 3, "French" }, { 4, "Jazz" }, { 5, "Road trip" },
};

static lv_obj_t * playlists_many(void)
{
    lv_obj_t * screen = playlists(SIX, 6, false);
    ui_PlaylistsScreen_set_playing(2);
    return screen;
}

static lv_obj_t * playlists_between(void)
{
    lv_obj_t * screen = playlists_many();
    lv_obj_scroll_to_y(lv_obj_get_child(screen, 0), 96, LV_ANIM_OFF);
    return screen;
}

static lv_obj_t * playlists_end(void)
{
    lv_obj_t * screen = playlists_many();
    lv_obj_scroll_to_y(lv_obj_get_child(screen, 0), 192, LV_ANIM_OFF);
    return screen;
}

static lv_obj_t * playlists_empty(void) { return playlists(NULL, 0, false); }
static lv_obj_t * playlists_scanning(void) { return playlists(NULL, 0, true); }

/* ---- WifiListScreen ---- */
static lv_obj_t * wifi_list(const ui_wifi_network_t * networks, int count, bool scanning)
{
    lv_obj_t * screen = open(&ui_WifiListScreen);
    ui_WifiListScreen_set(networks, count, scanning);
    return screen;
}

static lv_obj_t * wifi_list_scanning(void)
{
    lv_obj_t * screen = wifi_list(NULL, 0, true);
    /* So that the picture is taken when two parts of the signal are lit, as in Figma */
    for(int i = 0; i < 70; i++) { lv_tick_inc(10); lv_timer_handler(); }
    return screen;
}

static lv_obj_t * wifi_list_empty(void) { return wifi_list(NULL, 0, false); }

/* name, level, secured, supported, saved, connected, in_range */
static lv_obj_t * wifi_list_list(void)
{
    static const ui_wifi_network_t NETWORKS[] = {
        {"Home Wi-Fi",            3, true,  true, true,  true,  true},
        {"Mika's phone",          2, true,  true, true,  false, true},
        {"TP-Link_5C3E_Extender", 2, true,  true, false, false, true},
        {"Cafe Central",          1, false, true, false, false, true},
    };
    return wifi_list(NETWORKS, 4, false);
}

/* More networks than there are rows, with all the saved ones there can be. Not in Figma */
static lv_obj_t * wifi_list_full(void)
{
    static ui_wifi_network_t networks[32];
    for(int i = 0; i < 32; i++) {
        networks[i] = (ui_wifi_network_t){.level = 2, .secured = true, .supported = i != 3, .in_range = true};
        lv_snprintf(networks[i].name, sizeof(networks[i].name), "A network with a long name %02d", i);
        if(i >= 24) {  /* Out of range, and last, as the service orders them */
            networks[i].saved = true;
            networks[i].level = 0;
            networks[i].in_range = false;
        }
    }
    lv_obj_t * screen = wifi_list(networks, 32, false);
    lv_obj_t * list = lv_obj_get_child(screen, 0);
    ui_SettingsList_scroll_to(list, LV_COORD_MAX);
    return screen;
}

/* ---- Bluetooth ---- */
static lv_obj_t * bluetooth(ui_bluetooth_t state, const ui_headphones_t * headphones, int count)
{
    lv_obj_t * screen = open(&ui_BluetoothDevicesScreen);
    ui_BluetoothDevicesScreen_set(state, headphones, count);
    return screen;
}

static lv_obj_t * bluetooth_off(void) { return bluetooth(UI_BLUETOOTH_OFF, NULL, 0); }
static lv_obj_t * bluetooth_list(void)
{
    static const ui_headphones_t KNOWN[] = {
        {{1}, "WH-1000XM4", true, false, true,  80},
        {{2}, "Pixel Buds", true, false, false, -1},
    };
    return bluetooth(UI_BLUETOOTH_ON, KNOWN, 2);
}
/* These have no frame of their own */
static lv_obj_t * bluetooth_starting(void) { return bluetooth(UI_BLUETOOTH_STARTING, NULL, 0); }
static lv_obj_t * bluetooth_broken(void) { return bluetooth(UI_BLUETOOTH_BROKEN, NULL, 0); }
static lv_obj_t * bluetooth_firmware(void) { return bluetooth(UI_BLUETOOTH_OTHER_FIRMWARE, NULL, 0); }
static lv_obj_t * bluetooth_no_headphones(void) { return bluetooth(UI_BLUETOOTH_ON, NULL, 0); }

/* The most there can be, and a message on top */
static lv_obj_t * bluetooth_most(void)
{
    static ui_headphones_t known[UI_HEADPHONES_MAX];
    for(int i = 0; i < UI_HEADPHONES_MAX; i++) {
        known[i] = (ui_headphones_t){ .address = {(uint8_t)i}, .paired = true, .connecting = i == 0, .battery = -1 };
        lv_snprintf(known[i].name, sizeof(known[i].name), "Headphones with a long name %02d", i);
    }
    lv_obj_t * screen = bluetooth(UI_BLUETOOTH_ON, known, UI_HEADPHONES_MAX);
    ui_MessageDialog_open(&(ui_message_t){ .title = "Forget headphones?", .button = "Forget", .cancel = "Cancel",
                                           .text = "You will have to pair\nHeadphones with a long name 00 again." });
    return screen;
}

static lv_obj_t * headphones_found(int count, bool scanning)
{
    static const ui_headphones_t FOUND[] = {
        {{1}, "JBL Tune 520BT", false, false, false, -1},
        {{2}, "LE_WH-1000XM4 Living room", false, false, false, -1},
        {{3}, "Soundcore Life", false, false, false, -1},
    };
    lv_obj_t * screen = open(&ui_BluetoothAddScreen);
    ui_BluetoothAddScreen_set(FOUND, count, scanning);
    return screen;
}

/* So that the picture is taken when the symbol has its first colour again, as in Figma */
static lv_obj_t * after_a_blink(lv_obj_t * screen)
{
    for(int i = 0; i < 60; i++) { lv_tick_inc(10); lv_timer_handler(); }
    return screen;
}

static lv_obj_t * headphones_scanning(void) { return after_a_blink(headphones_found(0, true)); }
static lv_obj_t * headphones_found_some(void) { return headphones_found(3, true); }
static lv_obj_t * headphones_none(void) { return headphones_found(0, false); }
static lv_obj_t * headphones_found_all(void) { return headphones_found(3, false); }  /* Has no frame of its own */

static lv_obj_t * headphones_state(ui_headphones_state_t state, const char * name, int battery)
{
    ui_BluetoothStatusScreen_set(state, name, battery);
    return open(&ui_BluetoothStatusScreen);
}

static lv_obj_t * headphones_connecting(void)
{
    return after_a_blink(headphones_state(UI_HEADPHONES_CONNECTING, "WH-1000XM4", -1));
}
static lv_obj_t * headphones_connected(void) { return headphones_state(UI_HEADPHONES_CONNECTED, "WH-1000XM4", 80); }
static lv_obj_t * headphones_unknown(void) { return headphones_state(UI_HEADPHONES_CONNECTED, "WH-1000XM4", -1); }
static lv_obj_t * headphones_failed(void) { return headphones_state(UI_HEADPHONES_NOT_FOUND, "WH-1000XM4", -1); }
/* These have no frame of their own */
static lv_obj_t * headphones_not_paired(void) { return headphones_state(UI_HEADPHONES_NOT_PAIRED, "WH-1000XM4", -1); }
static lv_obj_t * headphones_no_music(void)
{
    return headphones_state(UI_HEADPHONES_NO_MUSIC, "Headphones with a very long name", -1);
}
static lv_obj_t * headphones_low(void) { return headphones_state(UI_HEADPHONES_CONNECTED, "Headphones with a very long name", 15); }

/* The most the LVGL heap has to hold: the full list, the keyboard over it, and a message on top of both */
static lv_obj_t * wifi_list_most(void)
{
    lv_obj_t * screen = wifi_list_full();
    ui_WifiStatusScreen_ask_password("A network with a long name 00");
    ui_MessageDialog_open(&(ui_message_t){ .title = "Forget network?",
                                           .text = "I will forget the password of A network with a long name 00.",
                                           .button = "Forget", .cancel = "Cancel" });
    return screen;
}

/* ---- The timer ----
 * The steps of a custom time are not in Figma. step is 0 for the hours, 1 for the minutes, 2 for the seconds */
static lv_obj_t * timer_set(void) { return open(&ui_TimerSetScreen); }

static lv_obj_t * timer_set_over(ui_sound_t sound, const ui_screen_t * screen)
{
    ui_sim_sound = sound;
    return open(screen);
}

static lv_obj_t * timer_set_music(void) { return timer_set_over(UI_SOUND_MUSIC, &ui_TimerSetScreen); }
static lv_obj_t * sleep_timer_music(void) { return timer_set_over(UI_SOUND_MUSIC, &ui_SleepTimerScreen); }
static lv_obj_t * sleep_timer_radio(void) { return timer_set_over(UI_SOUND_RADIO, &ui_SleepTimerScreen); }

static lv_obj_t * timer_custom(uint32_t seconds, int step)
{
    ui_init();
    ui_TimerCustom_open(seconds, NULL);
    if(step > 0) ui_TimerHoursScreen.swipe(LV_DIR_LEFT);
    if(step > 1) ui_TimerMinutesScreen.swipe(LV_DIR_LEFT);
    return finish_sliding();
}

static lv_obj_t * timer_hours_default(void) { return timer_custom(15 * 60, 0); }
static lv_obj_t * timer_hours_longest(void) { return timer_custom(24 * 60 * 60, 0); }
static lv_obj_t * timer_minutes_default(void) { return timer_custom(15 * 60, 1); }
static lv_obj_t * timer_seconds_default(void) { return timer_custom(15 * 60, 2); }
static lv_obj_t * timer_seconds_shortest(void) { return timer_custom(5, 2); }

static lv_obj_t * timer_shown(ui_timer_state_t state, uint32_t seconds, uint32_t left)
{
    ui_sim_timer_set(state, seconds, left * 1000);
    return open(&ui_TimerRunningScreen);
}

static lv_obj_t * timer_running(void) { return timer_shown(UI_TIMER_RUNNING, 600, 384); }
static lv_obj_t * timer_paused(void) { return timer_shown(UI_TIMER_PAUSED, 600, 384); }
static lv_obj_t * timer_finished(void) { return timer_shown(UI_TIMER_FINISHED, 600, 0); }
static lv_obj_t * timer_full(void) { return timer_shown(UI_TIMER_RUNNING, 86399, 86399); }
static lv_obj_t * timer_last(void) { return timer_shown(UI_TIMER_RUNNING, 5400, 5); }

static lv_obj_t * sleep_timer_shown(ui_timer_end_t end, uint32_t seconds, uint32_t left)
{
    ui_sim_timer_set(UI_TIMER_RUNNING, seconds, left * 1000);
    ui_sim_timer.end = end;
    return open(&ui_TimerRunningScreen);
}

static lv_obj_t * timer_sleep(void) { return sleep_timer_shown(UI_TIMER_STOPS_MUSIC, 1800, 1104); }
static lv_obj_t * timer_sleep_song(void) { return sleep_timer_shown(UI_TIMER_STOPS_AFTER_SONG, 204, 121); }

static lv_obj_t * ringing(bool alarm, bool timer)
{
    lv_obj_t * screen = open(&EMPTY);
    ui_RingingScreen_show(&(ui_ringing_t){ .alarm = alarm, .timer = timer, .hour = 6, .minute = 30, .timer_seconds = 600 });
    return screen;
}

static lv_obj_t * ringing_alarm(void) { return ringing(true, false); }
static lv_obj_t * ringing_timer(void) { return ringing(false, true); }
static lv_obj_t * ringing_both(void) { return ringing(true, true); }

/* Over the most there can be */
static lv_obj_t * ringing_over_most(void)
{
    lv_obj_t * screen = wifi_list_most();
    ui_RingingScreen_show(&(ui_ringing_t){ .alarm = true, .timer = true, .hour = 23, .minute = 59, .hour_24 = true });
    return screen;
}

/* The texts of the Figma frames */
static lv_obj_t * upload(ui_upload_state_t state, const char * address, const char * file)
{
    ui_init();
    ui_open_now(&ui_UploadScreen);
    ui_UploadScreen_set(&(ui_upload_t){
        .state = state, .address = address, .pin = "482913", .network = "Mika-upload", .password = "starlight",
        .file = file, .percent = 62, .files = 2,
    });
    return lv_scr_act();
}

/* ---- PhoneSetupScreen ---- */
static lv_obj_t * setup(ui_setup_state_t state, ui_wifi_state_t failure, const char * chosen)
{
    ui_init();
    ui_open_now(&ui_PhoneSetupScreen);
    ui_PhoneSetupScreen_set(&(ui_setup_t){
        .state = state, .failure = failure, .network = "Mika-3f7a", .password = "k7wm3xpqh4ne",
        .address = "http://192.168.4.1", .chosen = chosen,
    });
    /* As in wifi_connecting */
    if(state == UI_SETUP_JOINING) for(int i = 0; i < 40; i++) { lv_tick_inc(10); lv_timer_handler(); }
    return lv_scr_act();
}

static lv_obj_t * setup_waiting(void) { return setup(UI_SETUP_WAITING, 0, ""); }
static lv_obj_t * setup_phone(void) { return setup(UI_SETUP_PHONE, 0, ""); }
static lv_obj_t * setup_joining(void) { return setup(UI_SETUP_JOINING, 0, "Home Wi-Fi"); }
static lv_obj_t * setup_failed(void) { return setup(UI_SETUP_FAILED, UI_WIFI_WRONG_PASSWORD, "Home Wi-Fi"); }
static lv_obj_t * setup_starting(void) { return setup(UI_SETUP_STARTING, 0, ""); }
static lv_obj_t * setup_not_found(void) { return setup(UI_SETUP_FAILED, UI_WIFI_NOT_FOUND, "The Wonderful WiFi of the Wizard"); }
static lv_obj_t * setup_no_answer(void) { return setup(UI_SETUP_FAILED, UI_WIFI_NO_INTERNET, "Home Wi-Fi"); }

static lv_obj_t * upload_ready(void) { return upload(UI_UPLOAD_READY, "http://192.168.1.20", ""); }
static lv_obj_t * upload_hotspot(void) { return upload(UI_UPLOAD_HOTSPOT, "http://192.168.4.1", ""); }
static lv_obj_t * upload_uploading(void) { return upload(UI_UPLOAD_RECEIVING, "", "Paper Lanterns.mp3"); }
static lv_obj_t * upload_no_card(void) { return upload(UI_UPLOAD_NO_CARD, "", ""); }
static lv_obj_t * upload_unreadable(void) { return upload(UI_UPLOAD_UNREADABLE_CARD, "", ""); }
static lv_obj_t * upload_starting(void) { return upload(UI_UPLOAD_STARTING, "", ""); }
static lv_obj_t * upload_longest(void) { return upload(UI_UPLOAD_READY, "http://192.168.100.200", ""); }
static lv_obj_t * upload_long_name(void)
{
    return upload(UI_UPLOAD_RECEIVING, "", "01 - A song with quite a long name (live at the old theatre).flac");
}

/* ---- AlarmListScreen ---- */
static lv_obj_t * alarms(int count, bool clock_known, int next_minutes)
{
    /* The first five are in Figma */
    static const ui_alarm_item_t ALARMS[UI_ALARM_MAX] = {
        { 1, { 6, 30, 0x1F }, true },  { 2, { 9, 0, 0x60 }, true },    { 3, { 13, 15, 0x15 }, false },
        { 4, { 14, 0, 0x7F }, true },  { 5, { 22, 30, 0 }, true },     { 6, { 22, 44, 0x3F }, true },
        { 7, { 22, 58, 0x7E }, true }, { 8, { 23, 0, 0x01 }, false },  { 9, { 23, 8, 0x40 }, true },
        { 10, { 23, 59, 0x5F }, true },
    };
    lv_obj_t * screen = open(&ui_AlarmListScreen);
    ui_AlarmListScreen_set(ALARMS, count, clock_known, next_minutes);
    return screen;
}

static lv_obj_t * alarms_scrolled_to(int count, lv_coord_t y)
{
    lv_obj_t * screen = alarms(count, true, 440);
    lv_obj_scroll_to_y(lv_obj_get_child(screen, 0), y, LV_ANIM_OFF);
    return screen;
}

static lv_obj_t * alarms_list(void) { return alarms(3, true, 440); }
static lv_obj_t * alarms_scrolled(void) { return alarms_scrolled_to(5, 144); }
static lv_obj_t * alarms_empty(void) { return alarms(0, true, -1); }
static lv_obj_t * alarms_clock_not_set(void) { return alarms(3, false, -1); }
/* These have no frame of their own */
static lv_obj_t * alarms_one(void) { return alarms(1, true, 6 * 24 * 60 + 23 * 60 + 59); }
static lv_obj_t * alarms_four(void) { return alarms(4, true, -1); }
static lv_obj_t * alarms_ten_end(void) { return alarms_scrolled_to(UI_ALARM_MAX, 464); }
static lv_obj_t * alarms_24_hour(void)
{
    lv_obj_t * screen = alarms_ten_end();
    ui_AlarmListScreen_set_24_hour(true);
    return screen;
}

/* ---- LibraryScreen ----
 * The songs of the Figma frames. The second one of each plays. */
static const ui_sim_song_t ALL_SONGS[] = {
    {"Africa", "Toto"}, {"Autumn Leaves", "Bill Evans"}, {"Better Together", "Jack Johnson"},
    {"Blue in Green", "Miles Davis"}, {"Bohemian Rhapsody", "Queen"},
};
static const ui_sim_song_t FOLDER_SONGS[] = {
    {"Highway", "Sam Fender"}, {"Fast Car", "Tracy Chapman"}, {"Dreams", "Fleetwood Mac"},
    {"Ho Hey", "The Lumineers"}, {"Riptide", "Vance Joy"},
};
/* As the letters frame has them: none for '#', J, Q, U, X and Z, and the list is at A */
static const int LETTERS[UI_SONG_LETTERS] = {
    -1, 0, 1, 1, 1, 1, 1, 1, 1, 1, -1, 1, 1, 1, 1, 1, 1, -1, 1, 1, 1, -1, 1, 1, -1, 1, -1, 1,
};

static lv_obj_t * library(const ui_sim_song_t * songs, int count, bool scanning)
{
    ui_sim_songs = (ui_sim_songs_t) {.count = count, .songs = songs, .letters = LETTERS};
    lv_obj_t * screen = open(&ui_LibraryScreen);
    ui_LibraryScreen_set_playing(2);
    ui_LibraryScreen_update(scanning);
    return screen;
}

static lv_obj_t * library_list(void) { return library(ALL_SONGS, 5, false); }
static lv_obj_t * library_scanning_list(void) { return library(ALL_SONGS, 5, true); }
static lv_obj_t * library_scanning(void) { return library(NULL, 0, true); }
static lv_obj_t * library_empty(void) { return library(NULL, 0, false); }

/* The list is the first object of the screen */
static lv_obj_t * library_scrolled(void)
{
    lv_obj_t * screen = library_list();
    lv_obj_scroll_to_y(lv_obj_get_child(screen, 0), 64, LV_ANIM_OFF);
    return screen;
}

static lv_obj_t * library_folder(void)
{
    ui_sim_songs = (ui_sim_songs_t) {.count = 5, .songs = FOLDER_SONGS};
    open(&ui_ClockScreen);
    ui_LibraryScreen_open_folder(3, "Songs for the road trip");
    ui_open_now(&ui_LibraryFolderScreen);  /* Or it would still be sliding in */
    ui_LibraryScreen_set_playing(2);
    ui_LibraryScreen_update(false);
    return lv_scr_act();
}

/* The A-Z button is the last object of the screen */
static lv_obj_t * library_letters(void)
{
    lv_obj_t * screen = library_list();
    lv_event_send(lv_obj_get_child(screen, -1), LV_EVENT_CLICKED, NULL);
    return screen;
}

/* A long press on the third song. The list has its end and the title before the rows */
static lv_obj_t * library_actions(void)
{
    lv_obj_t * screen = library_list();
    lv_obj_t * row = lv_obj_get_child(lv_obj_get_child(screen, 0), 4);
    lv_event_send(row, LV_EVENT_PRESSED, NULL);
    lv_event_send(row, LV_EVENT_LONG_PRESSED, NULL);
    return screen;
}

/* ---- RadioStationsScreen ---- */
static lv_obj_t * stations(const char * const * names, int count, bool wifi, int playing, bool connecting)
{
    lv_obj_t * screen = open(&ui_RadioStationsScreen);
    ui_RadioStationsScreen_set(names, count, wifi);
    ui_RadioStationsScreen_set_playing(playing, connecting);
    return screen;
}

static const char * const FIVE[] = { "Groove Salad", "Radio Paradise", "Swiss Jazz", "FIP", "Drone Zone" };

static lv_obj_t * stations_list(void) { return stations(FIVE, 5, true, 1, false); }
static lv_obj_t * stations_empty(void) { return stations(NULL, 0, true, -1, false); }
static lv_obj_t * stations_no_wifi(void) { return stations(FIVE, 5, false, -1, false); }

/* As many stations as there can be, with names as long as they can be. Not in Figma */
static lv_obj_t * stations_full(void)
{
    static char names[UI_STATIONS_MAX][UI_STATION_NAME_LENGTH + 1];
    static const char * list[UI_STATIONS_MAX];
    for(int i = 0; i < UI_STATIONS_MAX; i++) {
        lv_snprintf(names[i], sizeof(names[i]), "%02d The station with a name that is as long as a name can be.....", i);
        list[i] = names[i];
    }
    lv_obj_t * screen = stations(list, UI_STATIONS_MAX, true, UI_STATIONS_MAX - 2, true);
    ui_SettingsList_scroll_to(lv_obj_get_child(screen, 0), LV_COORD_MAX);
    return screen;
}

/* ---- CalendarScreen ---- */
static lv_obj_t * calendar_event(void)
{
    ui_sim_calendar_reset();
    return open(&ui_CalendarScreen);
}
static lv_obj_t * calendar_without(ui_calendar_state_t state)
{
    ui_sim_calendar = (ui_calendar_t){ .state = state };
    return open(&ui_CalendarScreen);
}
static lv_obj_t * calendar_named(const char * name, uint32_t minutes)
{
    ui_sim_calendar_reset();
    lv_snprintf(ui_sim_calendar.name, sizeof(ui_sim_calendar.name), "%s", name);
    ui_sim_calendar.minutes = minutes;
    return open(&ui_CalendarScreen);
}
static lv_obj_t * calendar_long_name(void) { return calendar_named("Design review with the whole robotics team", 180); }
static lv_obj_t * calendar_now(void)
{
    ui_sim_calendar_reset();
    ui_sim_calendar.show = UI_EVENT_NOW;
    ui_sim_calendar.minutes = 40;
    ui_sim_calendar.has_then = true;
    ui_sim_calendar.then = (ui_date_time_t){ 2026, 12, 28, 16, 30 };
    lv_snprintf(ui_sim_calendar.then_name, sizeof(ui_sim_calendar.then_name), "Study group");
    return open(&ui_CalendarScreen);
}
static lv_obj_t * calendar_all_day(void)
{
    ui_sim_calendar_reset();
    ui_sim_calendar.show = UI_EVENT_WHOLE_DAY;
    lv_snprintf(ui_sim_calendar.name, sizeof(ui_sim_calendar.name), "Reading break");
    return open(&ui_CalendarScreen);
}
static void set_nothing_today(void)
{
    ui_sim_calendar_reset();
    ui_sim_calendar.show = UI_EVENT_NOTHING_TODAY;
    ui_sim_calendar.has_then = true;
    ui_sim_calendar.then_days = 1;
    ui_sim_calendar.then = (ui_date_time_t){ 2026, 12, 29, 9, 0 };
    lv_snprintf(ui_sim_calendar.then_name, sizeof(ui_sim_calendar.then_name), "Dentist");
}
static lv_obj_t * calendar_nothing_today(void)
{
    set_nothing_today();
    return open(&ui_CalendarScreen);
}
static lv_obj_t * calendar_old(void)
{
    ui_sim_calendar_reset();
    ui_sim_calendar.age_minutes = 190;
    ui_sim_calendar.late = true;
    ui_sim_calendar.connected = false;
    return open(&ui_CalendarScreen);
}
static lv_obj_t * calendar_not_set_up(void) { return calendar_without(UI_CALENDAR_NOT_SET_UP); }
static lv_obj_t * calendar_no_wifi(void) { return calendar_without(UI_CALENDAR_NO_WIFI); }
static lv_obj_t * calendar_bad_link(void) { return calendar_without(UI_CALENDAR_BAD_LINK); }
static lv_obj_t * calendar_loading(void) { return calendar_without(UI_CALENDAR_LOADING); }
static lv_obj_t * calendar_no_answer(void) { return calendar_without(UI_CALENDAR_NO_ANSWER); }

/* The longest of everything. Has no frame of its own, and neither do the next ones */
#define LONGEST_NAME "Wwwwwwwwwwwwwwwwwwww wwwwwwwwwwwwwwwwwwwwwwwww wwwwwwwwwwwwwwwwwwwwwwwwwwwwwwww wwwwwwwwwwwwww"
static lv_obj_t * calendar_longest(void)
{
    ui_sim_calendar_reset();
    ui_sim_calendar.show = UI_EVENT_NOW;
    ui_sim_calendar.hour_24 = true;
    ui_sim_calendar.start = (ui_date_time_t){ 2026, 12, 28, 20, 50 };
    ui_sim_calendar.end = (ui_date_time_t){ 2026, 12, 29, 20, 49 };
    ui_sim_calendar.minutes = 23 * 60 + 58;
    ui_sim_calendar.has_then = true;
    ui_sim_calendar.then = (ui_date_time_t){ 2026, 12, 28, 23, 50 };
    ui_sim_calendar.age_minutes = 23 * 60;
    ui_sim_calendar.late = true;
    lv_snprintf(ui_sim_calendar.name, sizeof(ui_sim_calendar.name), LONGEST_NAME);
    lv_snprintf(ui_sim_calendar.then_name, sizeof(ui_sim_calendar.then_name), LONGEST_NAME);
    return open(&ui_CalendarScreen);
}
static lv_obj_t * calendar_later_longest(void)
{
    set_nothing_today();
    lv_snprintf(ui_sim_calendar.then_name, sizeof(ui_sim_calendar.then_name), LONGEST_NAME);
    ui_sim_calendar.then_days = 6;
    ui_sim_calendar.then_weekday = 3;
    ui_sim_calendar.then.hour = 22;
    return open(&ui_CalendarScreen);
}
static lv_obj_t * calendar_nothing_ahead(void)
{
    ui_sim_calendar_reset();
    ui_sim_calendar.show = UI_EVENT_NOTHING_TODAY;
    return open(&ui_CalendarScreen);
}

/* ---- WeatherScreen, and the screens that it leads to ---- */
static lv_obj_t * weather(ui_weather_t now)
{
    ui_sim_weather.now = now;
    return open(&ui_WeatherScreen);
}
static lv_obj_t * weather_without(ui_weather_state_t state) { return weather((ui_weather_t){ .state = state }); }

static lv_obj_t * weather_ready(void) { return weather((ui_weather_t)WEATHER_READY); }
static lv_obj_t * weather_sunny(void)
{
    return weather((ui_weather_t){ .state = UI_WEATHER_READY, .place = "Vancouver", .sky = UI_SKY_CLEAR,
                                   .text = "Clear sky", .degrees = 24, .connected = true });
}
static lv_obj_t * weather_cold_night(void)
{
    return weather((ui_weather_t){ .state = UI_WEATHER_READY, .place = "Montr\xC3\xA9" "al", .sky = UI_SKY_PARTLY_CLOUDY,
                                   .night = true, .text = "Partly cloudy", .degrees = -12, .freezing = true,
                                   .age_minutes = 25, .connected = true });
}
static lv_obj_t * weather_old(void)
{
    return weather((ui_weather_t){ .state = UI_WEATHER_READY, .place = "Vancouver", .sky = UI_SKY_SNOW,
                                   .text = "Light snow", .degrees = -3, .freezing = true, .age_minutes = 3 * 60 + 10,
                                   .late = true });
}
static lv_obj_t * weather_loading(void) { return weather_without(UI_WEATHER_LOADING); }
static lv_obj_t * weather_no_wifi(void) { return weather_without(UI_WEATHER_NO_WIFI); }
static lv_obj_t * weather_no_place(void) { return weather_without(UI_WEATHER_NO_PLACE); }
static lv_obj_t * weather_no_answer(void) { return weather_without(UI_WEATHER_NO_ANSWER); }

/* The longest of every text. Not in Figma */
static lv_obj_t * weather_longest(void)
{
    return weather((ui_weather_t){ .state = UI_WEATHER_READY, .place = "Llanfairpwllgwyngyllgogerychwyrndrobwll",
                                   .sky = UI_SKY_THUNDER, .night = true, .text = "Thunder with hail", .degrees = -100,
                                   .age_minutes = 59, .late = true });
}
/* Each picture and saying that no frame has */
static lv_obj_t * weather_of(ui_sky_t sky, bool night, const char * text)
{
    return weather((ui_weather_t){ .state = UI_WEATHER_READY, .place = "Rome", .sky = sky, .night = night, .text = text,
                                   .degrees = 104, .age_minutes = 1, .connected = true });
}
static lv_obj_t * weather_clear_night(void) { return weather_of(UI_SKY_CLEAR, true, "Clear sky"); }
static lv_obj_t * weather_partly_day(void) { return weather_of(UI_SKY_PARTLY_CLOUDY, false, "Mostly clear"); }
static lv_obj_t * weather_partly_night(void) { return weather_of(UI_SKY_PARTLY_CLOUDY, true, "Mostly clear"); }
static lv_obj_t * weather_cloudy(void) { return weather_of(UI_SKY_CLOUDY, false, "Cloudy"); }
static lv_obj_t * weather_fog(void) { return weather_of(UI_SKY_FOG, false, "Fog"); }
static lv_obj_t * weather_snow(void) { return weather_of(UI_SKY_SNOW, false, "Snow"); }
static lv_obj_t * weather_thunder(void) { return weather_of(UI_SKY_THUNDER, false, "Thunderstorm"); }

static lv_obj_t * weather_settings(void) { return open(&ui_WeatherSettingsScreen); }
static lv_obj_t * weather_place_automatic(void) { return open(&ui_WeatherPlaceScreen); }
static lv_obj_t * weather_place_by_hand(void)
{
    ui_sim_weather.place = (ui_weather_place_t){ .chosen = { "Kyoto", "Kyoto, Japan" }, .found = "Vancouver" };
    return open(&ui_WeatherPlaceScreen);
}
static lv_obj_t * weather_cities(ui_cities_t search)
{
    ui_sim_weather.search = search;
    return open(&ui_WeatherCityScreen);
}
static lv_obj_t * weather_city_list(void) { return weather_cities(UI_CITIES_FOUND); }
static lv_obj_t * weather_city_searching(void) { return weather_cities(UI_CITIES_SEARCHING); }
static lv_obj_t * weather_city_none(void) { return weather_cities(UI_CITIES_NONE); }
static lv_obj_t * weather_city_no_answer(void) { return weather_cities(UI_CITIES_NO_ANSWER); }

/* As many cities as there can be, with names as long as they can be. Not in Figma */
static lv_obj_t * weather_city_full(void)
{
    static ui_city_t cities[8];
    for(int i = 0; i < 8; i++) {
        lv_snprintf(cities[i].name, sizeof(cities[i].name), "%d Llanfairpwllgwyngyllgogerychwyrndrobwllllantysiliogog", i);
        lv_snprintf(cities[i].detail, sizeof(cities[i].detail), "The region of the longest names of all, Great Britain");
    }
    ui_sim_weather.cities = cities;
    ui_sim_weather.count = 8;
    return weather_city_list();
}

/* ---- Relax ---- */
static lv_obj_t * relax_start(void) { return open(&ui_RelaxStartScreen); }
static lv_obj_t * relax_end(void) { return open(&ui_RelaxEndScreen); }

/* An activity in its active phase: the instruction has faded, and the controls are there */
static lv_obj_t * relax_active(const ui_screen_t * activity)
{
    lv_obj_t * screen = open(activity);
    tap(180, 180);
    for(int i = 0; i < 100; i++) { lv_tick_inc(10); lv_timer_handler(); }
    return screen;
}

static lv_obj_t * relax_breathe(void) { return open(&ui_RelaxBreatheScreen); }

/* The end of a breath, where the frames are, so many ms after the first one began. The waves are one object, so each layer
 * of the frame gets an empty one here, which begins where the wave really does */
static lv_obj_t * relax_breathe_until(uint32_t ms)
{
    static const char * const WAVES[] = { "Wave1", "Wave2", "Wave3", "Wave4" };
    lv_obj_t * screen = relax_active(&ui_RelaxBreatheScreen);
    while(ui_RelaxBreatheScreen_time() < ms) { lv_tick_inc(10); lv_timer_handler(); }
    ui_Relax_set_dark(true);  /* It stands still from here */
    for(int i = 0; i < 4; i++) {
        /* Figma's box starts 20 px beside the screen, where the edge is 20 px higher than at x = 20 */
        const lv_coord_t top = (lv_coord_t)(ui_RelaxBreatheScreen_edge(i, 20) - 20 + 0.5f);
        lv_obj_t * wave = lv_obj_create(screen);
        lv_obj_remove_style_all(wave);
        lv_obj_set_pos(wave, -20, top);
        lv_obj_set_size(wave, 400, 420 - top);
        UI_NAME(wave, WAVES[i]);
    }
    return screen;
}
static lv_obj_t * relax_breathe_in(void) { return relax_breathe_until(10000 + 4000 - 20); }
static lv_obj_t * relax_breathe_out(void) { return relax_breathe_until(2 * 10000 - 20); }
static lv_obj_t * relax_spiral(void) { return open(&ui_RelaxSpiralScreen); }

/* The finger follows the spiral up to this angle, and is then lifted */
static lv_obj_t * relax_spiral_traced(float end)
{
    lv_obj_t * screen = relax_active(&ui_RelaxSpiralScreen);
    float x = 0, y = 0;
    for(float angle = 0; angle < end;) {
        angle = LV_MIN(ui_Spiral_ahead(angle, 30), end);
        ui_Spiral_point(angle, &x, &y);
        touch((int)x, (int)y, LV_INDEV_STATE_PRESSED);
    }
    for(int i = 0; i < 20; i++) touch((int)x, (int)y, LV_INDEV_STATE_RELEASED);
    return screen;
}

static lv_obj_t * relax_spiral_tracing(void) { return relax_spiral_traced(10.21f); }
static lv_obj_t * relax_spiral_done(void) { return relax_spiral_traced(UI_SPIRAL_END); }

/* As it fades in. Its active phase begins once it can be seen, so keep it in the dark */
static lv_obj_t * relax_five_things(void)
{
    ui_Relax_set_dark(true);
    return open(&ui_RelaxFiveThingsScreen);
}
static lv_obj_t * relax_five_things_after(int taps)
{
    lv_obj_t * screen = relax_active(&ui_RelaxFiveThingsScreen);
    for(int i = 1; i < taps; i++) tap(180, 100);  /* relax_active did the first one */
    for(int i = 0; i < 50; i++) { lv_tick_inc(10); lv_timer_handler(); }  /* The ring fills */
    return screen;
}
static lv_obj_t * relax_five_things_counting(void) { return relax_five_things_after(2); }
static lv_obj_t * relax_five_things_done(void) { return relax_five_things_after(5); }
static lv_obj_t * relax_colors(void) { return open(&ui_RelaxColorsScreen); }
static lv_obj_t * relax_colors_looking(void) { return relax_active(&ui_RelaxColorsScreen); }
static lv_obj_t * relax_squiggle(void) { return open(&ui_RelaxSquiggleScreen); }

/* The numbers from 1 to 10 where Figma has them. Its first frame has them elsewhere than the others */
static const lv_point_t NUMBERS_AT_FIRST[10] = {
    { 139, 254 }, { 65, 168 }, { 276, 154 }, { 289, 267 }, { 220, 69 },
    { 85, 257 }, { 163, 119 }, { 123, 79 }, { 236, 233 }, { 216, 300 },
};
static const lv_point_t NUMBERS[10] = {
    { 110, 235 }, { 60, 165 }, { 288, 150 }, { 278, 240 }, { 225, 70 },
    { 75, 100 }, { 165, 108 }, { 130, 55 }, { 205, 232 }, { 185, 172 },
};

static lv_obj_t * relax_numbers(void)
{
    ui_RelaxNumbersScreen_set_places(NUMBERS_AT_FIRST);
    return open(&ui_RelaxNumbersScreen);
}

static lv_obj_t * relax_numbers_found(int count)
{
    ui_RelaxNumbersScreen_set_places(NUMBERS);
    lv_obj_t * screen = relax_active(&ui_RelaxNumbersScreen);
    for(int i = 0; i < count; i++) tap(NUMBERS[i].x, NUMBERS[i].y);
    for(int i = 0; i < 100; i++) { lv_tick_inc(10); lv_timer_handler(); }
    return screen;
}

static lv_obj_t * relax_numbers_finding(void) { return relax_numbers_found(3); }
static lv_obj_t * relax_numbers_done(void) { return relax_numbers_found(10); }

static lv_obj_t * relax_squiggle_following(void)
{
    lv_obj_t * screen = relax_active(&ui_RelaxSquiggleScreen);
    for(int i = 0; i < 1471; i++) { lv_tick_inc(10); lv_timer_handler(); }  /* Where the dot is in Figma */
    return screen;
}

/* Only the controls, on the empty active phase of a screen that no list has. The reference is
 * RelaxNumbersScreen:finding with the numbers painted in the background colour */
static void create_only_controls(lv_obj_t * screen) { ui_Relax_begin(screen, &(ui_relax_activity_t){ .waits = true }); }
static const ui_screen_t ONLY_CONTROLS = { .name = "RelaxControls", .create = create_only_controls };
static lv_obj_t * relax_controls(void) { return relax_active(&ONLY_CONTROLS); }

const ui_scenario_t ui_scenarios[] = {
    { "TimerSetScreen", "default", timer_set },
    { "TimerSetScreen", "music", timer_set_music },      /* Not in Figma, as the next two */
    { "SleepTimerScreen", "music", sleep_timer_music },
    { "SleepTimerScreen", "radio", sleep_timer_radio },
    { "TimerHoursScreen", "default", timer_hours_default },
    { "TimerHoursScreen", "longest", timer_hours_longest },
    { "TimerMinutesScreen", "default", timer_minutes_default },
    { "TimerSecondsScreen", "default", timer_seconds_default },
    { "TimerSecondsScreen", "shortest", timer_seconds_shortest },
    { "TimerRunningScreen", "running", timer_running },
    { "TimerRunningScreen", "paused", timer_paused },
    { "TimerRunningScreen", "finished", timer_finished },  /* Not in Figma, as the next four */
    { "TimerRunningScreen", "sleep", timer_sleep },
    { "TimerRunningScreen", "sleep-song", timer_sleep_song },
    { "TimerRunningScreen", "full", timer_full },
    { "TimerRunningScreen", "last", timer_last },
    { "AlarmListScreen", "list", alarms_list },
    { "AlarmListScreen", "scrolled", alarms_scrolled },
    { "AlarmListScreen", "empty", alarms_empty },
    { "AlarmListScreen", "clock-not-set", alarms_clock_not_set },
    { "AlarmListScreen", "one", alarms_one },
    { "AlarmListScreen", "four", alarms_four },
    { "AlarmListScreen", "ten_end", alarms_ten_end },
    { "AlarmListScreen", "24_hour", alarms_24_hour },
    { "RingingScreen", "alarm", ringing_alarm },
    { "RingingScreen", "timer", ringing_timer },
    { "RingingScreen", "both", ringing_both },            /* Not in Figma */
    { "RingingScreen", "over_most", ringing_over_most },  /* Not in Figma: for the heap */
    { "UploadScreen", "ready", upload_ready },
    { "UploadScreen", "hotspot", upload_hotspot },
    { "UploadScreen", "uploading", upload_uploading },
    { "UploadScreen", "no-card", upload_no_card },
    { "UploadScreen", "unreadable_card", upload_unreadable },  /* These have no frame of their own */
    { "UploadScreen", "starting", upload_starting },
    { "UploadScreen", "longest_address", upload_longest },
    { "UploadScreen", "long_name", upload_long_name },
    { "AppMenuScreen", "page-1", menu_page_1 },
    { "AppMenuScreen", "page-2", menu_page_2 },
    { "AppMenuScreen", "unread", menu_unread },
    { "AppMenuScreen", "theme-rose", menu_rose },
    { "ColorPickerScreen", "opened", colours_opened },
    { "ColorPickerScreen", "choosing", colours_choosing },
    { "ColorPickerScreen", "locked", colours_locked },
    { "ColorPickerScreen", "choosing_yellow", colours_choosing_yellow },  /* Not in Figma, as is the next */
    { "ColorPickerScreen", "choosing_edge", colours_choosing_edge },
    { "MoodIntroScreen", "default", mood_intro },
    { "MoodIntroScreen", "asked", mood_asked },
    { "MoodIntroScreen", "from-menu", mood_from_menu },
    { "MoodPickerScreen", "default", mood_default },
    { "MoodPickerScreen", "saved-happy", mood_saved_happy },
    { "MoodPickerScreen", "saved-neutral", mood_saved_neutral },
    { "MoodPickerScreen", "saved-sad", mood_saved_sad },
    { "MoodPickerScreen", "change", mood_change },
    { "MoodPickerScreen", "no-date", mood_no_date },
    { "MoodPickerScreen", "theme-amber", mood_amber },
    { "MoodChartScreen", "default", mood_chart_full },
    { "MoodChartScreen", "partly", mood_chart_partly },
    { "MoodChartScreen", "earlier", mood_chart_earlier },
    { "MoodChartScreen", "missed", mood_chart_missed },
    { "MoodChartScreen", "sunday", mood_chart_sunday },
    { "MoodChartScreen", "nothing", mood_chart_nothing },
    { "MessagesScreen", "messages", messages_messages },
    { "MessagesScreen", "empty", messages_empty },
    { "MessagesScreen", "unread", messages_unread },
    { "MessagesScreen", "one", messages_one },
    { "MessagesScreen", "most", messages_most_top },
    { "MessagesScreen", "most_middle", messages_most_middle },
    { "MessagesScreen", "most_end", messages_most_end },
    { "MessagesSettingsScreen", "default", messages_settings_default },
    { "MessagesSettingsScreen", "off", messages_settings_off },
    { "PlaylistsScreen", "default", playlists_default },
    { "PlaylistsScreen", "marked", playlists_marked },
    { "PlaylistsScreen", "long", playlists_long },
    { "PlaylistsScreen", "long_end", playlists_long_end },
    { "PlaylistsScreen", "many", playlists_many },
    { "PlaylistsScreen", "between", playlists_between },
    { "PlaylistsScreen", "end", playlists_end },
    { "PlaylistsScreen", "empty", playlists_empty },
    { "PlaylistsScreen", "scanning", playlists_scanning },
    { "LibraryScreen", "list", library_list },
    { "LibraryScreen", "scrolled", library_scrolled },
    { "LibraryScreen", "folder", library_folder },
    { "LibraryScreen", "scanning-list", library_scanning_list },
    { "LibraryScreen", "scanning", library_scanning },
    { "LibraryScreen", "empty", library_empty },
    { "LibraryScreen", "letters", library_letters },
    { "LibraryScreen", "actions", library_actions },
    { "CalendarScreen", "event", calendar_event },
    { "CalendarScreen", "long-name", calendar_long_name },
    { "CalendarScreen", "now", calendar_now },
    { "CalendarScreen", "all-day", calendar_all_day },
    { "CalendarScreen", "nothing-today", calendar_nothing_today },
    { "CalendarScreen", "old", calendar_old },
    { "CalendarScreen", "not-set-up", calendar_not_set_up },
    { "CalendarScreen", "no-wifi", calendar_no_wifi },
    { "CalendarScreen", "bad-link", calendar_bad_link },
    { "CalendarScreen", "loading", calendar_loading },
    { "CalendarScreen", "no-answer", calendar_no_answer },
    { "CalendarScreen", "longest", calendar_longest },              /* These have no frame of their own */
    { "CalendarScreen", "later_longest", calendar_later_longest },
    { "CalendarScreen", "nothing_ahead", calendar_nothing_ahead },
    { "WeatherScreen", "ready", weather_ready },
    { "WeatherScreen", "sunny", weather_sunny },
    { "WeatherScreen", "cold-night", weather_cold_night },
    { "WeatherScreen", "old", weather_old },
    { "WeatherScreen", "loading", weather_loading },
    { "WeatherScreen", "no-wifi", weather_no_wifi },
    { "WeatherScreen", "no-place", weather_no_place },
    { "WeatherScreen", "no-answer", weather_no_answer },
    { "WeatherScreen", "longest", weather_longest },          /* These have no frame of their own */
    { "WeatherScreen", "clear_night", weather_clear_night },
    { "WeatherScreen", "partly_day", weather_partly_day },
    { "WeatherScreen", "partly_night", weather_partly_night },
    { "WeatherScreen", "cloudy", weather_cloudy },
    { "WeatherScreen", "fog", weather_fog },
    { "WeatherScreen", "snow", weather_snow },
    { "WeatherScreen", "thunder", weather_thunder },
    { "WeatherSettingsScreen", "default", weather_settings },
    { "WeatherPlaceScreen", "automatic", weather_place_automatic },
    { "WeatherPlaceScreen", "by-hand", weather_place_by_hand },
    { "WeatherCityScreen", "list", weather_city_list },
    { "WeatherCityScreen", "searching", weather_city_searching },
    { "WeatherCityScreen", "none", weather_city_none },
    { "WeatherCityScreen", "no-answer", weather_city_no_answer },
    { "WeatherCityScreen", "full", weather_city_full },       /* Not in Figma */
    { "RelaxStartScreen", "default", relax_start },
    { "RelaxBreatheScreen", "default", relax_breathe },
    { "RelaxBreatheScreen", "in", relax_breathe_in },
    { "RelaxBreatheScreen", "out", relax_breathe_out },
    { "RelaxSpiralScreen", "default", relax_spiral },
    { "RelaxSpiralScreen", "tracing", relax_spiral_tracing },
    { "RelaxSpiralScreen", "done", relax_spiral_done },
    { "RelaxFiveThingsScreen", "default", relax_five_things },
    { "RelaxFiveThingsScreen", "counting", relax_five_things_counting },
    { "RelaxFiveThingsScreen", "done", relax_five_things_done },
    { "RelaxColorsScreen", "prompt", relax_colors },
    { "RelaxColorsScreen", "looking", relax_colors_looking },
    { "RelaxNumbersScreen", "default", relax_numbers },
    { "RelaxNumbersScreen", "finding", relax_numbers_finding },
    { "RelaxNumbersScreen", "done", relax_numbers_done },
    { "RelaxSquiggleScreen", "default", relax_squiggle },
    { "RelaxSquiggleScreen", "following", relax_squiggle_following },
    { "RelaxControls", "default", relax_controls },
    { "RelaxEndScreen", "default", relax_end },
    { "WelcomeScreen", "default", welcome },
    { "NowPlayingScreen", "playing", now_playing_playing },
    { "NowPlayingScreen", "headphones", now_playing_headphones },
    { "NowPlayingScreen", "headphones-live", now_playing_live_headphones },
    { "NowPlayingScreen", "headphones-no-card", now_playing_no_card_headphones },
    { "NowPlayingScreen", "unread", now_playing_unread },
    { "NowPlayingScreen", "unreadable-unread", now_playing_unreadable_unread },
    { "NowPlayingScreen", "theme-mint", now_playing_mint },
    { "NowPlayingScreen", "paused", now_playing_paused },
    { "NowPlayingScreen", "nothing-playing", now_playing_nothing },
    { "NowPlayingScreen", "long-texts", now_playing_long },
    { "NowPlayingScreen", "no-card", now_playing_no_card },
    { "NowPlayingScreen", "unreadable-card", now_playing_unreadable },
    { "NowPlayingScreen", "searching", now_playing_searching },
    { "NowPlayingScreen", "no-songs", now_playing_no_songs },
    { "NowPlayingScreen", "timer", now_playing_timer },
    { "NowPlayingScreen", "timer-long-texts", now_playing_long_timer },
    { "NowPlayingScreen", "timer-no-card", now_playing_no_card_timer },
    { "NowPlayingScreen", "live", now_playing_live },
    { "NowPlayingScreen", "connecting", now_playing_connecting },
    { "NowPlayingScreen", "stopped", now_playing_stopped },
    { "NowPlayingScreen", "live-no-song", now_playing_live_no_song },
    { "NowPlayingScreen", "live-long-texts", now_playing_live_long },
    { "NowPlayingScreen", "live-timer", now_playing_live_timer },
    { "NowPlayingScreen", "connecting-timer", now_playing_connecting_timer },
    { "NowPlayingScreen", "stopped-timer", now_playing_stopped_timer },
    { "NowPlayingScreen", "live-timer-long-texts", now_playing_live_long_timer },
    { "NowPlayingScreen", "marks", now_playing_marks },
    { "NowPlayingScreen", "marks-long-texts", now_playing_long_marks },
    { "NowPlayingScreen", "marks-no-card", now_playing_no_card_marks },
    { "NowPlayingScreen", "marks-live", now_playing_live_marks },
    { "NowPlayingScreen", "marks-connecting", now_playing_connecting_marks },
    { "NowPlayingScreen", "marks-stopped", now_playing_stopped_marks },
    { "RadioStationsScreen", "list", stations_list },
    { "RadioStationsScreen", "empty", stations_empty },
    { "RadioStationsScreen", "no-wifi", stations_no_wifi },
    { "RadioStationsScreen", "full", stations_full },
    { "CoverFlowScreen", "default", cover_flow_default },
    { "CoverFlowScreen", "loading", cover_flow_loading },
    { "CoverFlowScreen", "first", cover_flow_first },
    { "CoverFlowScreen", "last", cover_flow_last },
    { "CoverFlowScreen", "none", cover_flow_none },
    { "CoverFlowScreen", "long_name", cover_flow_long_name },
    { "CurvedTitle", "cover_flow", title_cover_flow },
    { "CurvedTitle", "to_do", title_to_do },
    { "CurvedTitle", "mood_intro", title_mood_intro },
    { "CurvedTitle", "mood_picker", title_mood_picker },
    { "CurvedTitle", "messages", title_messages },
    { "CurvedTitle", "relax_start", title_relax_start },
    { "ClockScreen", "default", clock_screen },
    { "ClockScreen", "next-event", clock_event },
    { "ClockScreen", "long_event", clock_event_long },            /* These have no frame of their own */
    { "ClockScreen", "whole_day_event", clock_event_whole_day },
    { "QuickSettingsScreen", "default", quick_settings },
    /* The other states have no frame of their own */
    { "QuickSettingsScreen", "muted", quick_muted },
    { "QuickSettingsScreen", "lowest", quick_lowest },
    { "QuickSettingsScreen", "highest", quick_highest },
    { "QuickSettingsScreen", "connecting", quick_connecting },
    { "QuickSettingsScreen", "no_internet", quick_no_internet },
    { "QuickSettingsScreen", "failed", quick_failed },
    { "QuickSettingsScreen", "bluetooth", quick_bluetooth },
    { "QuickSettingsScreen", "headphones", quick_headphones },
    { "QuickSettingsScreen", "bluetooth-off", quick_bluetooth_off },
    { "QuickSettingsScreen", "bluetooth-failed", quick_bluetooth_failed },
    { "KeyboardScreen", "default", keyboard_default },
    { "KeyboardScreen", "letters", keyboard_letters },
    { "KeyboardScreen", "capitals_locked", keyboard_capitals_locked },
    { "KeyboardScreen", "digits", keyboard_digits },
    { "KeyboardScreen", "symbols", keyboard_symbols },
    { "KeyboardScreen", "password_hidden", keyboard_password_hidden },
    { "KeyboardScreen", "password_shown", keyboard_password_shown },
    { "KeyboardScreen", "long_hidden", keyboard_long_hidden },
    { "KeyboardScreen", "long_shown", keyboard_long_shown },
    { "KeyboardScreen", "pressed", keyboard_pressed },
    { "KeyboardTestScreen", "default", keyboard_test },  /* Not part of normal firmware */
    { "SettingsScreen", "top", settings_top },
    { "SettingsScreen", "top-with-bluetooth", settings_bluetooth },
    { "SettingsScreen", "scrolled", settings_scrolled },
    { "SettingsScreen", "end", settings_end },
    { "SettingsScreen", "display", settings_display },
    { "SettingsScreen", "about", settings_about },
    { "ClockSettingsScreen", "default", clock_default },
    { "ClockSettingsScreen", "24_hour", clock_24_hour },
    { "ClockSettingsScreen", "unknown", clock_unknown },
    { "ClockSettingsScreen", "city", clock_city },
    { "ClockSettingsScreen", "long_city", clock_long_city },
    { "AmPmScreen", "default", am_pm_default },
    { "AmPmScreen", "morning", am_pm_morning },
    { "AmPmScreen", "neither", am_pm_neither },
    { "DateYearScreen", "default", date_year_default },
    { "DateYearScreen", "first", date_year_first },
    { "DateMonthScreen", "default", date_month_default },
    { "DateDayScreen", "default", date_day_default },
    { "DateDayScreen", "leap", date_day_leap },
    { "DateDayScreen", "february", date_day_february },
    { "TimezoneScreen", "regions", timezone_regions },
    { "TimezoneScreen", "regions_by_hand", timezone_regions_by_hand },
    { "TimezoneScreen", "cities", timezone_cities },
    { "TimezoneScreen", "cities_chosen", timezone_cities_chosen },
    { "TimezoneScreen", "cities_long_title", timezone_cities_long_title },
    { "TimezoneScreen", "names_too_long", timezone_names_too_long },  /* Not in Figma */
    /* The other states and pages have no frame of their own */
    { "SettingsScreen", "default", settings },
    { "SettingsScreen", "pressed", settings_pressed },
    { "DisplaySettingsScreen", "lowest", display_lowest },
    { "DisplaySettingsScreen", "highest", display_highest },
    { "DimAfterScreen", "default", dim_after },
    { "TurnOffAfterScreen", "default", turn_off_after },
    { "TurnOffAfterScreen", "end", turn_off_after_end },
    { "SoundSettingsScreen", "default", sound_top },
    { "SoundSettingsScreen", "changed", sound_changed },
    { "SoundSettingsScreen", "treble", sound_treble },
    { "SoundSettingsScreen", "end", sound_end },
    { "StorageScreen", "measuring", storage_measuring },
    { "StorageScreen", "card", storage_card },
    { "StorageScreen", "no_card", storage_no_card },
    { "StorageScreen", "nothing", storage_nothing },
    { "AboutScreen", "unknown", about_unknown },
    { "LicencesScreen", "default", licences },
    { "LicencesScreen", "end", licences_end },
    { "LicenceScreen", "default", licence },
    { "LicenceScreen", "end", licence_end },
    { "SettingsTestScreen", "default", settings_test },  /* Not part of normal firmware */
    { "MessageDialog", "error", message_error },
    { "MessageDialog", "confirm", message_confirm },
    { "MessageDialog", "forget-network", message_forget_network },
    { "MessageDialog", "clear-moods", message_clear_moods },
    { "MessageDialog", "forget-headphones", message_forget_headphones },
    { "MessageDialog", "reset_failed", message_reset_failed },
    { "MessageDialog", "short", message_short },
    { "MessageDialog", "four_lines", message_four_lines },
    { "MessageDialog", "too_long", message_too_long },
    { "AlarmHourScreen", "default", alarm_hour_default },
    { "AlarmHourScreen", "two_digits", alarm_hour_two_digits },
    { "AlarmHourScreen", "wrapped", alarm_hour_wrapped },
    { "AlarmHourScreen", "dragging", alarm_hour_dragging },
    { "AlarmMinuteScreen", "default", alarm_minute_default },
    { "AlarmMinuteScreen", "wide", alarm_minute_wide },
    { "AlarmMinuteScreen", "wrapped", alarm_minute_wrapped },
    { "WifiListScreen", "scanning", wifi_list_scanning },
    { "WifiListScreen", "list", wifi_list_list },
    { "WifiListScreen", "empty", wifi_list_empty },
    /* These have no frame of their own */
    { "WifiListScreen", "full", wifi_list_full },
    { "WifiListScreen", "most", wifi_list_most },
    { "PhoneSetupScreen", "waiting", setup_waiting },
    { "PhoneSetupScreen", "phone-connected", setup_phone },
    { "PhoneSetupScreen", "joining", setup_joining },
    { "PhoneSetupScreen", "failed", setup_failed },
    { "PhoneSetupScreen", "starting", setup_starting },  /* These have no frame of their own */
    { "PhoneSetupScreen", "not_found", setup_not_found },
    { "PhoneSetupScreen", "no_answer", setup_no_answer },
    { "BluetoothDevicesScreen", "off", bluetooth_off },
    { "BluetoothDevicesScreen", "list", bluetooth_list },
    { "BluetoothDevicesScreen", "scanning", headphones_scanning },
    { "BluetoothDevicesScreen", "found", headphones_found_some },
    { "BluetoothDevicesScreen", "none", headphones_none },
    { "BluetoothDevicesScreen", "connecting", headphones_connecting },
    { "BluetoothDevicesScreen", "connected", headphones_connected },
    { "BluetoothDevicesScreen", "connected-battery-unknown", headphones_unknown },
    { "BluetoothDevicesScreen", "failed", headphones_failed },
    { "BluetoothDevicesScreen", "starting", bluetooth_starting },
    { "BluetoothDevicesScreen", "broken", bluetooth_broken },
    { "BluetoothDevicesScreen", "other-firmware", bluetooth_firmware },
    { "BluetoothDevicesScreen", "no-headphones", bluetooth_no_headphones },
    { "BluetoothDevicesScreen", "most", bluetooth_most },
    { "BluetoothDevicesScreen", "found-all", headphones_found_all },
    { "BluetoothDevicesScreen", "not-paired", headphones_not_paired },
    { "BluetoothDevicesScreen", "no-music", headphones_no_music },
    { "BluetoothDevicesScreen", "battery-low", headphones_low },
    { "WifiStatusScreen", "connecting", wifi_connecting },
    { "WifiStatusScreen", "connected", wifi_connected },
    { "WifiStatusScreen", "failed", wifi_failed },
    { "WifiStatusScreen", "not_found", wifi_not_found },
    { "WifiStatusScreen", "no_internet", wifi_no_internet },
    { "WifiStatusScreen", "long_name", wifi_long_name },
    { "AlarmRepeatScreen", "default", alarm_repeat_default },
    { "AlarmRepeatScreen", "afternoon", alarm_repeat_afternoon },
    { "AlarmRepeatScreen", "every_day", alarm_repeat_every_day },
    { "AlarmRepeatScreen", "24_hour", alarm_repeat_24_hour },
    { "LowBatteryScreen", "warning", low_battery_warning },
    { "LowBatteryScreen", "shutting-down", low_battery_shutting_down },
    { "LowBatteryScreen", "first_warning", low_battery_first_warning },
    { "LowBatteryScreen", "empty", low_battery_empty },
    { "ToDoScreen", "default", todo_default },
    { "ToDoScreen", "empty", todo_empty },
    { "ToDoScreen", "finished", todo_finished },
    { "ToDoScreen", "long", todo_long },
    { "ToDoScreen", "long_end", todo_long_end },
    { 0 }
};
