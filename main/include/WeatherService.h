/**
 * The weather now, for WeatherScreen. "Weather" in docs/feature-design.md has the rules, the services that are asked, and
 * their terms.
 *
 * While there is internet, it is asked for every half hour, by a task that gives way to all others, so that it never holds
 * up sound. Without internet nothing happens, and nothing is said: the last weather stays, and gets older. After a day it
 * is no longer shown. It is not kept over a restart, because writing it to flash that often could disturb sound.
 *
 * The place is that of the internet connection, or a city that the user chose, which is kept in the settings.
 *
 * Nothing is published. A screen that shows this asks now and then, because the age changes all the time.
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 */
#pragma once
#include <cstdint>
#include <string>

bool Weather_Start();

struct WeatherPlace {
    char name[64];    // Such as Vancouver. UTF-8, and never empty
    char detail[64];  // To tell it from others of that name, such as British Columbia, Canada. May be empty
    int32_t latitude, longitude;  // In hundredths of a degree, which is about a kilometre
    bool operator==(const WeatherPlace& other) const;
};

enum WeatherSky : uint8_t {
    WEATHER_CLEAR,
    WEATHER_PARTLY_CLOUDY,
    WEATHER_CLOUDY,
    WEATHER_FOG,
    WEATHER_RAIN,
    WEATHER_SNOW,
    WEATHER_THUNDER,
};

struct WeatherReport {
    int16_t tenths;  // Of a degree Celsius
    uint8_t code;    // Of the World Meteorological Organization
    bool day;        // The sun is up there
    bool operator==(const WeatherReport&) const = default;
};

enum WeatherState : uint8_t {
    WEATHER_LOADING,    // There is none yet, but it is being asked for
    WEATHER_READY,      // There is a report, which can be old
    WEATHER_NO_WIFI,    // None, and no internet to ask for it
    WEATHER_NO_PLACE,   // None, because the place of the internet connection was not found
    WEATHER_NO_ANSWER,  // None, because the weather service did not answer. It is asked again
};

struct WeatherInfo {
    WeatherState state;
    WeatherReport report;  // Only if it is WEATHER_READY, as are the next two
    uint32_t age_minutes;
    bool late;       // There should have been a newer one by now
    bool connected;  // To the internet
    std::string place;  // Its name. Empty if it is not known
};
WeatherInfo Weather_Get();

// The user looks at the weather, until this is called with false. It is asked for at once if the last try failed, and
// tried again more often.
void Weather_Watch(bool watching);

// ---- The place ----
struct WeatherPlaces {
    bool automatic;       // Otherwise chosen by hand
    WeatherPlace chosen;  // Only if it is not automatic
    std::string found;    // The name of the one that was found last from the internet connection, or empty. It is only
                          // looked for while automatic
};
WeatherPlaces Weather_GetPlaces();
void Weather_SetAutomatic();

// Looks for cities of this name. A search takes the place of the one before.
void Weather_Search(const std::string& name);

enum WeatherSearch : uint8_t {
    WEATHER_SEARCHING,
    WEATHER_FOUND,      // There is at least one
    WEATHER_NONE,       // No such city
    WEATHER_NOT_ASKED,  // No internet, or no answer
};
constexpr int WEATHER_MOST_CITIES = 8;

WeatherSearch Weather_SearchState();
int Weather_CityCount();
bool Weather_City(int i, WeatherPlace* city);  // Of those that were found, the best one first. False if there is no such one

// Makes it the place. False, and nothing changes, if there is no such one any more
bool Weather_ChooseCity(int i);
