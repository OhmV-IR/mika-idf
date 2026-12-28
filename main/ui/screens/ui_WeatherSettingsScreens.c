#include "../ui.h"

#include <string.h>

#define LOOK_MS     500
#define MOST_NAME   40   /* Letters of a city that can be typed */

/* Only one of the three screens exists at a time. Valid only while it is open */
static lv_obj_t * s_screen;
static lv_obj_t * s_list;  /* NULL without one */
static lv_timer_t * s_timer;

/* The place, asked for once for all rows, because each row is drawn by itself */
static ui_weather_place_t s_place;

static void stop_looking(void)
{
    lv_timer_del(s_timer);
}

/* ---- WeatherSettingsScreen ---- */

/* The automatic place can be found while the screen is open */
static void look_at_place(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    ui_weather_place_t place;
    ui_event_weather_place(&place);
    if(place.automatic == s_place.automatic && strcmp(place.found, s_place.found) == 0) return;
    s_place = place;
    lv_obj_invalidate(s_list);
}

static void describe_place(int i, ui_detail_t * detail)
{
    LV_UNUSED(i);
    detail->name = "Place";
    detail->chevron = true;
    const char * found = s_place.found;
    if(!s_place.automatic) lv_snprintf(detail->text, sizeof(detail->text), "%s", s_place.chosen.name);
    else lv_snprintf(detail->text, sizeof(detail->text), "Automatic%s%s", found[0] ? ": " : "", found);
}

static void on_place(int i)
{
    LV_UNUSED(i);
    ui_open(&ui_WeatherPlaceScreen);
}

static void on_fahrenheit(lv_event_t * e)
{
    const bool on = !ui_event_fahrenheit();
    ui_event_set_fahrenheit(on);
    ui_SettingsRow_set_on(lv_event_get_current_target(e), on);
}

static void create_settings(lv_obj_t * screen)
{
    static const ui_details_t PLACE = { .describe = describe_place, .tapped = on_place };

    ui_event_weather_place(&s_place);
    s_list = ui_SettingsList_create(screen, "Weather");
    lv_obj_t * place = ui_SettingsList_add_details(s_list, 1, &PLACE);
    lv_obj_t * fahrenheit = ui_SettingsList_add_switch(s_list, NULL, "Fahrenheit", on_fahrenheit, NULL);
    ui_SettingsRow_set_on(fahrenheit, ui_event_fahrenheit());
    UI_NAME(place, "PlaceRow");
    UI_NAME(fahrenheit, "FahrenheitRow");
    LV_UNUSED(place);
    ui_SettingsList_lift_mascot(s_list);
    s_timer = lv_timer_create(look_at_place, LOOK_MS, NULL);
}

const ui_screen_t ui_WeatherSettingsScreen = {
    .name = "WeatherSettingsScreen",
    .create = create_settings,
    .destroy = stop_looking,
};

/* ---- Asking for a city ---- */
static void on_name(const char * name)
{
    if(name[strspn(name, " ")] == '\0') return;  /* Nothing to look for */
    ui_event_city_search(name);
    ui_open(&ui_WeatherCityScreen);  /* Does nothing if this came from there, and it sees the new search by itself */
}

static void ask_for_city(void)
{
    ui_KeyboardScreen_open(&(ui_keyboard_t){ .prompt = "Which city?", .max_length = MOST_NAME, .confirmed = on_name });
}

/* ---- WeatherPlaceScreen ---- */
enum { ROW_AUTOMATIC, ROW_CHOSEN, ROW_CITY, PLACE_ROWS };

static void describe_choice(int i, ui_detail_t * detail)
{
    if(i == ROW_AUTOMATIC) {
        detail->name = "Automatic";
        detail->tick = s_place.automatic;
        lv_snprintf(detail->text, sizeof(detail->text), "%s", s_place.found);
    }
    else if(i == ROW_CHOSEN) {
        detail->name = s_place.chosen.name;
        detail->tick = true;
        lv_snprintf(detail->text, sizeof(detail->text), "%s", s_place.chosen.detail);
    }
    else {
        detail->name = "Choose a city";
        detail->chevron = true;
        lv_snprintf(detail->text, sizeof(detail->text), "Type its name");
    }
}

/* The chosen city has a row only while it is the place */
static void show_chosen(const lv_obj_t * first)
{
    lv_obj_t * chosen = lv_obj_get_child(s_list, (int32_t)lv_obj_get_index(first) + ROW_CHOSEN);
    ui_SettingsRow_set_visible(chosen, !s_place.automatic);
    UI_NAME(chosen, s_place.automatic ? NULL : "ChosenRow");
    ui_SettingsList_lift_mascot(s_list);
}

static void on_choice(int i)
{
    if(i == ROW_CITY) ask_for_city();
    if(i != ROW_AUTOMATIC || s_place.automatic) return;
    ui_event_weather_automatic();
    ui_event_weather_place(&s_place);
    show_chosen(lv_obj_get_child(s_list, -PLACE_ROWS));
    lv_obj_invalidate(s_list);
}

static void create_place(lv_obj_t * screen)
{
    static const ui_details_t ROWS = { .describe = describe_choice, .tapped = on_choice };
    static const char * const LAYERS[PLACE_ROWS] = { "AutomaticRow", NULL, "CityRow" };

    ui_event_weather_place(&s_place);
    s_list = ui_SettingsList_create(screen, "Place");
    lv_obj_t * first = ui_SettingsList_add_details(s_list, PLACE_ROWS, &ROWS);
    for(int i = 0; i < PLACE_ROWS; i++) {
        lv_obj_t * row = lv_obj_get_child(s_list, (int32_t)lv_obj_get_index(first) + i);
        UI_NAME(row, LAYERS[i]);
        LV_UNUSED(row);
    }
    LV_UNUSED(LAYERS);
    show_chosen(first);
    s_timer = lv_timer_create(look_at_place, LOOK_MS, NULL);
}

const ui_screen_t ui_WeatherPlaceScreen = {
    .name = "WeatherPlaceScreen",
    .create = create_place,
    .destroy = stop_looking,
};

/* ---- WeatherCityScreen ---- */
static bool s_shown;          /* It has content, about s_cities */
static ui_cities_t s_cities;

static void describe_city(int i, ui_detail_t * detail)
{
    static ui_city_t city;  /* detail keeps a pointer to the name while the row is drawn */
    if(!ui_event_city(i, &city)) return;
    detail->name = city.name;
    lv_snprintf(detail->text, sizeof(detail->text), "%s", city.detail);
}

static void on_city(int i)
{
    if(ui_event_city_choose(i)) ui_open(&ui_WeatherScreen);
}

static void on_again(lv_event_t * e)
{
    LV_UNUSED(e);
    ask_for_city();
}

static void add_cities(void)
{
    static const ui_details_t ROWS = { .describe = describe_city, .tapped = on_city };
    static const char * const LAYERS[] = { "City1Row", "City2Row", "City3Row", "City4Row" };

    s_list = ui_SettingsList_create(s_screen, "Which one?");
    const int count = ui_event_city_count();
    lv_obj_t * first = ui_SettingsList_add_details(s_list, count, &ROWS);
    for(int i = 0; i < LV_MIN(count, (int)(sizeof(LAYERS) / sizeof(LAYERS[0]))); i++) {
        lv_obj_t * row = lv_obj_get_child(s_list, (int32_t)lv_obj_get_index(first) + i);
        UI_NAME(row, LAYERS[i]);
        LV_UNUSED(row);
    }
    LV_UNUSED(LAYERS);
    ui_SettingsList_lift_mascot(s_list);
}

static void look_at_cities(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    const ui_cities_t cities = ui_event_city_state();
    if(s_shown && cities == s_cities) return;
    if(s_shown) ui_ignore_touch();  /* Or it would press what only just appeared under it */
    s_shown = true;
    s_cities = cities;
    lv_obj_clean(s_screen);
    s_list = NULL;
    if(cities == UI_CITIES_FOUND) {
        add_cities();
        return;
    }

    const bool searching = cities == UI_CITIES_SEARCHING;
    ui_SettingsTitle_create(s_screen, "City");
    lv_obj_t * mascot = lv_img_create(s_screen);
    lv_img_set_src(mascot, &ui_img_mascot4);
    lv_obj_set_pos(mascot, 135, searching ? 68 : 50);
    UI_NAME(mascot, "Mascot");
    if(searching) {
        ui_add_message(s_screen, "Looking for\nthat city...", 190);
        return;
    }
    ui_add_message(s_screen, cities == UI_CITIES_NONE ? "I do not know\na city with\nthat name."
                                                      : "I cannot look it\nup now. Is the\nWi-Fi on?", 156);
    ui_add_main_button(s_screen, "Try again", 252, on_again);
}

static void create_city(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_screen = screen;
    s_shown = false;
    look_at_cities(NULL);
    s_timer = lv_timer_create(look_at_cities, LOOK_MS, NULL);
}

const ui_screen_t ui_WeatherCityScreen = {
    .name = "WeatherCityScreen",
    .create = create_city,
    .destroy = stop_looking,
};
