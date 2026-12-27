// What WeatherScreen and the screens that it leads to ask for, see main/ui/ui_events.h. Runs on the UI task, so nothing
// here may wait.
#include "ui_events.h"

#include <cstdio>

#include "Settings.h"
#include "WeatherLogic.h"
#include "WeatherService.h"

static ui_weather_state_t State_Shown(WeatherState state) {
    switch (state) {
        case WEATHER_READY:
            return UI_WEATHER_READY;
        case WEATHER_NO_WIFI:
            return UI_WEATHER_NO_WIFI;
        case WEATHER_NO_PLACE:
            return UI_WEATHER_NO_PLACE;
        case WEATHER_NO_ANSWER:
            return UI_WEATHER_NO_ANSWER;
        default:
            return UI_WEATHER_LOADING;
    }
}

static ui_sky_t Sky_Shown(WeatherSky sky) {
    switch (sky) {
        case WEATHER_CLEAR:
            return UI_SKY_CLEAR;
        case WEATHER_PARTLY_CLOUDY:
            return UI_SKY_PARTLY_CLOUDY;
        case WEATHER_FOG:
            return UI_SKY_FOG;
        case WEATHER_RAIN:
            return UI_SKY_RAIN;
        case WEATHER_SNOW:
            return UI_SKY_SNOW;
        case WEATHER_THUNDER:
            return UI_SKY_THUNDER;
        default:
            return UI_SKY_CLOUDY;
    }
}

void ui_event_weather_now(ui_weather_t* weather) {
    const WeatherInfo info = Weather_Get();
    const WeatherWords words = Weather_Describe(info.report.code);
    *weather = {};
    weather->state = State_Shown(info.state);
    snprintf(weather->place, sizeof(weather->place), "%s", info.place.c_str());
    weather->sky = Sky_Shown(words.sky);
    weather->night = !info.report.day;
    weather->text = words.text;
    weather->degrees = Weather_Degrees(info.report.tenths, SETTING_FAHRENHEIT.Get());
    weather->freezing = Weather_Degrees(info.report.tenths, false) <= 0;
    weather->age_minutes = info.age_minutes;
    weather->late = info.late;
    weather->connected = info.connected;
}

void ui_event_weather_watch(bool watching) {
    Weather_Watch(watching);
}

bool ui_event_fahrenheit(void) {
    return SETTING_FAHRENHEIT.Get();
}

void ui_event_set_fahrenheit(bool on) {
    SETTING_FAHRENHEIT.Set(on);
}

static ui_city_t City_Shown(const WeatherPlace& place) {
    ui_city_t city = {};
    snprintf(city.name, sizeof(city.name), "%s", place.name);
    snprintf(city.detail, sizeof(city.detail), "%s", place.detail);
    return city;
}

void ui_event_weather_place(ui_weather_place_t* place) {
    const WeatherPlaces places = Weather_GetPlaces();
    *place = {};
    place->automatic = places.automatic;
    place->chosen = City_Shown(places.chosen);
    snprintf(place->found, sizeof(place->found), "%s", places.found.c_str());
}

void ui_event_weather_automatic(void) {
    Weather_SetAutomatic();
}

void ui_event_city_search(const char* name) {
    Weather_Search(name);
}

ui_cities_t ui_event_city_state(void) {
    switch (Weather_SearchState()) {
        case WEATHER_FOUND:
            return UI_CITIES_FOUND;
        case WEATHER_NONE:
            return UI_CITIES_NONE;
        case WEATHER_NOT_ASKED:
            return UI_CITIES_NO_ANSWER;
        default:
            return UI_CITIES_SEARCHING;
    }
}

int ui_event_city_count(void) {
    return Weather_CityCount();
}

bool ui_event_city(int i, ui_city_t* city) {
    WeatherPlace place = {};
    if (!Weather_City(i, &place)) {
        return false;
    }
    *city = City_Shown(place);
    return true;
}

bool ui_event_city_choose(int i) {
    return Weather_ChooseCity(i);
}
