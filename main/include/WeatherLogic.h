// What the weather service sends and gets, and what its numbers mean. For WeatherService.cpp and
// ui_weather.cpp, everything else uses WeatherService.h. Uses only standard C++, so tests/ can run it on a PC.
//
// The services and their terms are in docs/feature-design.md, under "Weather".
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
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
