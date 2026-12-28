#include "WeatherLogic.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "JsonRead.h"

const char* const WEATHER_PLACE_URL = "https://ipwho.is/?fields=success,city,latitude,longitude";

bool WeatherPlace::operator==(const WeatherPlace& other) const {
    return strcmp(name, other.name) == 0 && strcmp(detail, other.detail) == 0 && latitude == other.latitude &&
           longitude == other.longitude;
}

// Cuts it off where it does not fit, but not in the middle of a character
template <size_t SIZE>
static void Copy(const std::string& text, char (&to)[SIZE]) {
    size_t length = text.size();
    if (length >= SIZE) {
        length = SIZE - 1;
        while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0) == 0x80) {
            length--;
        }
    }
    memcpy(to, text.data(), length);
    to[length] = '\0';
}

static std::string Text_Of(std::string_view object, const char* name) {
    std::string_view value;
    std::string text;
    return Json_Member(object, name, &value) && Json_Text(value, &text) ? text : "";
}

static bool Number_Of(std::string_view object, const char* name, double lowest, double highest, double* number) {
    std::string_view value;
    return Json_Member(object, name, &value) && Json_Number(value, number) && *number >= lowest && *number <= highest;
}

// ---- The place ----

static bool Read_Position(std::string_view object, WeatherPlace* place) {
    double latitude = 0;
    double longitude = 0;
    if (!Number_Of(object, "latitude", -90, 90, &latitude) || !Number_Of(object, "longitude", -180, 180, &longitude)) {
        return false;
    }
    place->latitude = static_cast<int32_t>(std::lround(latitude * 100));
    place->longitude = static_cast<int32_t>(std::lround(longitude * 100));
    return true;
}

std::optional<WeatherPlace> Weather_ReadPlace(std::string_view answer) {
    WeatherPlace place = {};
    std::string_view success;
    if (!Json_Member(answer, "success", &success) || success != "true" || !Read_Position(answer, &place)) {
        return std::nullopt;
    }
    const std::string city = Text_Of(answer, "city");
    Copy(city.empty() ? "Here" : city, place.name);  // Some connections are only known by their country
    return place;
}

// Tabs are in no name: Json_Text makes them spaces
std::string Weather_PlaceToText(const WeatherPlace& place) {
    char text[WEATHER_PLACE_TEXT + 1];
    snprintf(text, sizeof(text), "%d\t%d\t%s\t%s", static_cast<int>(place.latitude), static_cast<int>(place.longitude),
             place.name, place.detail);
    return text;
}

std::optional<WeatherPlace> Weather_PlaceFromText(const std::string& text) {
    const size_t second = text.find('\t');
    const size_t name = second == std::string::npos ? second : text.find('\t', second + 1);
    const size_t detail = name == std::string::npos ? name : text.find('\t', name + 1);
    if (detail == std::string::npos || detail == name + 1) {
        return std::nullopt;
    }
    WeatherPlace place = {};
    char* end = nullptr;
    const long latitude = std::strtol(text.c_str(), &end, 10);
    const bool latitude_read = end == text.c_str() + second && second > 0;
    const long longitude = std::strtol(text.c_str() + second + 1, &end, 10);
    if (!latitude_read || end != text.c_str() + name || name == second + 1 || std::labs(latitude) > 9000 ||
        std::labs(longitude) > 18000) {
        return std::nullopt;
    }
    place.latitude = static_cast<int32_t>(latitude);
    place.longitude = static_cast<int32_t>(longitude);
    Copy(text.substr(name + 1, detail - name - 1), place.name);
    Copy(text.substr(detail + 1), place.detail);
    return place;
}

// ---- Looking for a city ----

std::string Weather_SearchUrl(std::string_view name) {
    while (!name.empty() && name.front() == ' ') {
        name.remove_prefix(1);
    }
    while (!name.empty() && name.back() == ' ') {
        name.remove_suffix(1);
    }
    if (name.empty()) {
        return "";
    }
    std::string url = "https://geocoding-api.open-meteo.com/v1/search?count=" + std::to_string(WEATHER_MOST_CITIES) +
                      "&language=en&format=json&name=";
    for (const char letter : name) {
        const bool plain = (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
                           (letter >= '0' && letter <= '9') || letter == '-' || letter == '.' || letter == '_';
        char code[4] = {letter, '\0'};
        if (!plain) {
            snprintf(code, sizeof(code), "%%%02X", static_cast<unsigned>(static_cast<unsigned char>(letter)));
        }
        url += code;
    }
    return url;
}

int Weather_ReadCities(std::string_view answer, WeatherPlace* cities, int most) {
    std::string_view member;
    if (!Json_Member(answer, "results", &member)) {
        // Without results the answer is still an object, with the time it took. One that is cut off or something else is not
        return Json_Member(answer, "generationtime_ms", &member) ? 0 : -1;
    }
    int count = 0;
    Json_Each(member, [&](std::string_view result) {
        WeatherPlace city = {};
        const std::string name = Text_Of(result, "name");
        if (!name.empty() && Read_Position(result, &city)) {
            const std::string region = Text_Of(result, "admin1");
            const std::string country = Text_Of(result, "country");
            Copy(name, city.name);
            Copy(region.empty() || country.empty() ? region + country : region + ", " + country, city.detail);
            cities[count++] = city;
        }
        return count < most;
    });
    return count;
}

// ---- The weather ----

std::string Weather_ReportUrl(const WeatherPlace& place) {
    char url[160];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f&current=temperature_2m,weather_code,is_day",
             place.latitude / 100.0, place.longitude / 100.0);
    return url;
}

std::optional<WeatherReport> Weather_ReadReport(std::string_view answer) {
    std::string_view current;
    double degrees = 0;
    double code = 0;
    double day = 0;
    if (!Json_Member(answer, "current", &current) || !Number_Of(current, "temperature_2m", -100, 100, &degrees) ||
        !Number_Of(current, "weather_code", 0, 99, &code) || !Number_Of(current, "is_day", 0, 1, &day)) {
        return std::nullopt;
    }
    return WeatherReport{static_cast<int16_t>(std::lround(degrees * 10)), static_cast<uint8_t>(code), day != 0};
}

// The codes that Open-Meteo uses, from its documentation
WeatherWords Weather_Describe(int code) {
    switch (code) {
        case 0:
            return {WEATHER_CLEAR, "Clear sky"};
        case 1:
            return {WEATHER_CLEAR, "Mostly clear"};
        case 2:
            return {WEATHER_PARTLY_CLOUDY, "Partly cloudy"};
        case 3:
            return {WEATHER_CLOUDY, "Cloudy"};
        case 45:
            return {WEATHER_FOG, "Fog"};
        case 48:
            return {WEATHER_FOG, "Freezing fog"};
        case 51:
            return {WEATHER_RAIN, "Light drizzle"};
        case 53:
            return {WEATHER_RAIN, "Drizzle"};
        case 55:
            return {WEATHER_RAIN, "Heavy drizzle"};
        case 56:
        case 57:
            return {WEATHER_RAIN, "Freezing drizzle"};
        case 61:
            return {WEATHER_RAIN, "Light rain"};
        case 63:
            return {WEATHER_RAIN, "Rain"};
        case 65:
            return {WEATHER_RAIN, "Heavy rain"};
        case 66:
        case 67:
            return {WEATHER_RAIN, "Freezing rain"};
        case 71:
            return {WEATHER_SNOW, "Light snow"};
        case 73:
            return {WEATHER_SNOW, "Snow"};
        case 75:
            return {WEATHER_SNOW, "Heavy snow"};
        case 77:
            return {WEATHER_SNOW, "Snow grains"};
        case 80:
            return {WEATHER_RAIN, "Light showers"};
        case 81:
            return {WEATHER_RAIN, "Showers"};
        case 82:
            return {WEATHER_RAIN, "Heavy showers"};
        case 85:
            return {WEATHER_SNOW, "Snow showers"};
        case 86:
            return {WEATHER_SNOW, "Heavy snow showers"};
        case 95:
        case 97:
            return {WEATHER_THUNDER, "Thunderstorm"};
        case 96:
        case 99:
            return {WEATHER_THUNDER, "Thunder and hail"};
        default:
            return {WEATHER_CLOUDY, "Unusual weather"};
    }
}

int Weather_Degrees(int tenths_celsius, bool fahrenheit) {
    const double degrees = tenths_celsius / 10.0;
    return static_cast<int>(std::lround(fahrenheit ? degrees * 9 / 5 + 32 : degrees));
}
