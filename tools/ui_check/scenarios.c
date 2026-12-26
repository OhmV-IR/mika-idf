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
#include "ui_sim.h"
#include "ui.h"
#include "screens/ui_CurvedTitleTestScreens.h"

ui_sim_asked_t ui_sim_asked;

void ui_event_opened(void) {}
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
void ui_event_set_volume(int percent) { ui_sim_asked.volume = percent; }
void ui_event_set_muted(bool muted) { ui_sim_asked.muted = muted; }
void ui_event_set_brightness(int percent) { ui_sim_asked.brightness = percent; }
void ui_event_set_dim_after(int seconds) { ui_sim_asked.dim_after = seconds; }
void ui_event_set_off_after(int seconds) { ui_sim_asked.off_after = seconds; }
void ui_event_measure_storage(void) { ui_sim_asked.measured++; }
void ui_event_factory_reset(void) { ui_sim_asked.resets++; }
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

void ui_event_test_save(void) {}
void ui_event_test_look(void) {}

static lv_obj_t * open(const ui_screen_t * screen)
{
    ui_init();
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
static lv_obj_t * clock_screen(void)
{
    lv_obj_t * screen = open(&ui_ClockScreen);
    ui_ClockScreen_set_time(15, 42);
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

static lv_obj_t * message_forget_network(void)
{
    return message("Forget network?", "I will forget the password of Home Wi-Fi.", "Forget", "Cancel");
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

/* The six rows of the design. Some of their pages are not built yet */
static lv_obj_t * six_settings(lv_coord_t scroll)
{
    static const ui_settings_page_t PAGES[] = {
        { "Wi-Fi",   "WifiRow",    &ui_img_wifi,    &EMPTY },
        { "Display", "DisplayRow", &ui_img_display, &EMPTY },
        { "Sound",   "SoundRow",   &ui_img_sound,   &EMPTY },
        { "Clock",   "ClockRow",   &ui_img_clock,   &EMPTY },
        { "Storage", "StorageRow", &ui_img_storage, &EMPTY },
        { "About",   "AboutRow",   &ui_img_about,   &EMPTY },
    };
    ui_SettingsScreen_use_pages(PAGES, 6);
    lv_obj_t * screen = open(&ui_SettingsScreen);
    ui_SettingsScreen_use_pages(NULL, 0);
    ui_SettingsList_scroll_to(lv_obj_get_child(screen, 0), scroll);
    return screen;
}

static lv_obj_t * settings_top(void) { return six_settings(0); }
static lv_obj_t * settings_scrolled(void) { return six_settings(64); }
static lv_obj_t * settings_end(void) { return six_settings(LV_COORD_MAX); }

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
        {"Livebox-4F2A",          1, true,  true, false, false, true},
    };
    return wifi_list(NETWORKS, 5, false);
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

const ui_scenario_t ui_scenarios[] = {
    { "WelcomeScreen", "default", welcome },
    { "CurvedTitle", "cover_flow", title_cover_flow },
    { "CurvedTitle", "to_do", title_to_do },
    { "CurvedTitle", "mood_intro", title_mood_intro },
    { "CurvedTitle", "mood_picker", title_mood_picker },
    { "CurvedTitle", "messages", title_messages },
    { "CurvedTitle", "relax_start", title_relax_start },
    { "ClockScreen", "default", clock_screen },
    { "QuickSettingsScreen", "default", quick_settings },
    /* The other states have no frame of their own */
    { "QuickSettingsScreen", "muted", quick_muted },
    { "QuickSettingsScreen", "lowest", quick_lowest },
    { "QuickSettingsScreen", "highest", quick_highest },
    { "QuickSettingsScreen", "connecting", quick_connecting },
    { "QuickSettingsScreen", "no_internet", quick_no_internet },
    { "QuickSettingsScreen", "failed", quick_failed },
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
    { 0 }
};
