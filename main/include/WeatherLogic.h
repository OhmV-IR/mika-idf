// What the weather service sends and gets, what its numbers mean, and when to ask it again. For WeatherService.cpp and
// ui_weather.cpp, everything else uses WeatherService.h. Uses only standard C++, so tests/ can run it on a PC.
//
// The services and their terms are in docs/feature-design.md, under "Weather".
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ratio>
#include <string>
#include <string_view>

#include "WeatherService.h"

// ---- The place ----

// From the answer to PLACE_URL: the town that the internet connection is in. Empty if it has none
extern const char* const WEATHER_PLACE_URL;
std::optional<WeatherPlace> Weather_ReadPlace(std::string_view answer);

// As a line for the settings, and back. Empty if it is not one
std::string Weather_PlaceToText(const WeatherPlace& place);
std::optional<WeatherPlace> Weather_PlaceFromText(const std::string& text);
constexpr size_t WEATHER_PLACE_TEXT = 2 * sizeof(WeatherPlace::name) + 16;  // No longer than this

// ---- Looking for a city ----

// Empty if there is nothing to look for
std::string Weather_SearchUrl(std::string_view name);

// Fills in up to `most` cities. How many there are, or -1 if this is no answer
int Weather_ReadCities(std::string_view answer, WeatherPlace* cities, int most);

// ---- The weather ----

std::string Weather_ReportUrl(const WeatherPlace& place);
std::optional<WeatherReport> Weather_ReadReport(std::string_view answer);

// What a code of the World Meteorological Organization is called, in the words of WeatherScreen
struct WeatherWords {
    WeatherSky sky;
    const char* text;  // At most 18 letters, so that it fits
};
WeatherWords Weather_Describe(int code);

// Whole degrees to show
int Weather_Degrees(int tenths_celsius, bool fahrenheit);

// ---- When to ask ----

#ifndef WEATHER_MINUTE_MS
#define WEATHER_MINUTE_MS 60000  // The tests have shorter ones
#endif
using WeatherMinutes = std::chrono::duration<int64_t, std::ratio<WEATHER_MINUTE_MS, 1000>>;

class WeatherSchedule {
    public:
        using Time = std::chrono::steady_clock::time_point;

        static constexpr WeatherMinutes AGAIN_AFTER{30};
        static constexpr WeatherMinutes FIRST_RETRY{1};  // After a failure, then twice as long each time
        static constexpr WeatherMinutes LONGEST_RETRY{30};

        // When to ask next. At once after the start
        Time Due() const { return due; }

        void AskNow(Time now) {
            due = now;
            retry = FIRST_RETRY;
        }

        // `watched`: the user is waiting for it, so it is tried again after the shortest time
        void Finished(bool worked, bool watched, Time now) {
            if (worked) {
                due = now + AGAIN_AFTER;
                retry = FIRST_RETRY;
            } else if (watched) {
                due = now + FIRST_RETRY;
                retry = FIRST_RETRY;
            } else {
                due = now + retry;
                retry = retry * 2 < LONGEST_RETRY ? retry * 2 : LONGEST_RETRY;
            }
            failed = !worked;
        }

        bool Failed() const { return failed; }  // The last time

    private:
        Time due = {};
        WeatherMinutes retry = FIRST_RETRY;
        bool failed = false;
};
