#include "WeatherService.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <optional>

#include "AskSchedule.h"
#include "Events.h"
#include "Services.h"
#include "Settings.h"
#include "WeatherDriver.h"
#include "WeatherLogic.h"

using std::chrono::steady_clock;

// How old a report can be until it is late, and until it says nothing about the weather now
static constexpr AskMinutes LATE_AFTER{45};
static constexpr AskMinutes FORGET_AFTER{24 * 60};
static constexpr AskMinutes FIND_PLACE_AGAIN{24 * 60};

// The task looks this often if there is internet. An EventInbox would tell it at once, but takes about 1 KB of internal
// memory, and nobody notices these seconds
static constexpr std::chrono::milliseconds LOOK_EVERY(ASK_MINUTE_MS / 20);

// Held while using anything below. Never held while asking a service, so the UI task never waits for that
static std::mutex s_mutex;
static std::condition_variable s_wake;
static bool s_woken = false;
static AskSchedule s_schedule;
static bool s_watched = false;

static std::optional<WeatherPlace> s_found;  // From the internet connection
static steady_clock::time_point s_found_at;
static std::string s_found_on;               // The network that it was found on
static bool s_place_failed = false;          // There is none, because it was not found

static std::optional<WeatherReport> s_report;
static steady_clock::time_point s_report_at;
static uint32_t s_place_number = 0;          // A new one whenever the place changes. An answer about another is not used

static std::string s_search;                 // What to look for next, or empty
static uint32_t s_search_number = 0;
static WeatherSearch s_search_state = WEATHER_NONE;
static PsramVector<WeatherPlace> s_cities;

static std::optional<WeatherPlace> Chosen() {
    return Weather_PlaceFromText(SETTING_WEATHER_PLACE.Get());
}

static bool Wifi_Now(WifiStatus* wifi) {
    Event event;
    if (!Events_Latest(EVENT_WIFI, &event)) {
        return false;
    }
    *wifi = event.wifi;
    return true;
}

static bool Is_Connected() {
    WifiStatus wifi = {};
    return Wifi_Now(&wifi) && wifi.state == WIFI_CONNECTED;
}

// With the lock held
static void Wake() {
    s_woken = true;
    s_wake.notify_all();
}

// With the lock held. What is known is about another place
static void Place_Changed() {
    s_place_number++;
    s_report.reset();
    s_schedule = {};
    Wake();
}

// ---- What others ask ----

WeatherInfo Weather_Get() {
    const std::optional<WeatherPlace> chosen = Chosen();
    WifiStatus wifi = {};
    const bool known = Wifi_Now(&wifi);
    WeatherInfo info = {};
    info.connected = known && wifi.state == WIFI_CONNECTED;
    const auto now = steady_clock::now();
    std::lock_guard<std::mutex> lock(s_mutex);
    info.place = chosen ? chosen->name : s_found ? s_found->name : "";
    const auto age = now - s_report_at;
    if (s_report && age < FORGET_AFTER) {
        info.state = WEATHER_READY;
        info.report = *s_report;
        info.age_minutes = static_cast<uint32_t>(std::chrono::floor<AskMinutes>(age).count());
        info.late = age >= LATE_AFTER;
    } else if (!info.connected) {
        // While it joins a network, it may soon be there
        info.state = known && wifi.state == WIFI_CONNECTING ? WEATHER_LOADING : WEATHER_NO_WIFI;
    } else if (!s_schedule.Failed()) {
        info.state = WEATHER_LOADING;
    } else {
        info.state = s_place_failed && !chosen ? WEATHER_NO_PLACE : WEATHER_NO_ANSWER;
    }
    return info;
}

void Weather_Watch(bool watching) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_watched = watching;
    if (watching && s_schedule.Failed()) {
        s_schedule.AskNow(steady_clock::now());
        Wake();
    }
}

WeatherPlaces Weather_GetPlaces() {
    const std::optional<WeatherPlace> chosen = Chosen();
    std::lock_guard<std::mutex> lock(s_mutex);
    return {!chosen, chosen.value_or(WeatherPlace{}), s_found ? s_found->name : ""};
}

// Empty for automatic
static void Set_Place(const std::string& place) {
    if (SETTING_WEATHER_PLACE.Get() == place) {
        return;
    }
    SETTING_WEATHER_PLACE.Set(place);
    std::lock_guard<std::mutex> lock(s_mutex);
    Place_Changed();
}

void Weather_SetAutomatic() {
    Set_Place("");
}

void Weather_Search(const std::string& name) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_search_number++;
    s_cities.clear();
    s_search = Weather_SearchUrl(name);
    s_search_state = s_search.empty() ? WEATHER_NONE : WEATHER_SEARCHING;
    Wake();
}

WeatherSearch Weather_SearchState() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_search_state;
}

int Weather_CityCount() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return static_cast<int>(s_cities.size());
}

bool Weather_City(int i, WeatherPlace* city) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (i < 0 || static_cast<size_t>(i) >= s_cities.size()) {
        return false;
    }
    *city = s_cities[i];
    return true;
}

bool Weather_ChooseCity(int i) {
    WeatherPlace city = {};
    if (!Weather_City(i, &city)) {
        return false;
    }
    Set_Place(Weather_PlaceToText(city));
    return true;
}

// ---- The task ----

static void Look_For_City() {
    std::string url;
    uint32_t number = 0;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_search.empty()) {
            return;
        }
        url.swap(s_search);
        number = s_search_number;
    }
    PsramString answer;
    PsramVector<WeatherPlace> cities(WEATHER_MOST_CITIES);
    int count = -1;
    if (Is_Connected() && WeatherDriver_Get(url.c_str(), &answer)) {
        count = Weather_ReadCities(answer, cities.data(), WEATHER_MOST_CITIES);
    }
    cities.resize(std::max(count, 0));
    std::lock_guard<std::mutex> lock(s_mutex);
    if (number != s_search_number) {
        return;  // The user looks for something else by now
    }
    s_cities.swap(cities);
    s_search_state = count > 0 ? WEATHER_FOUND : count == 0 ? WEATHER_NONE : WEATHER_NOT_ASKED;
}

// Finds the town of the internet connection, if it is time to. After a failure, the one there was is still good. `number` is
// that of the place, and follows if this changes it. False if the user chose another place meanwhile
static bool Find_Place(const std::string& network, uint32_t* number) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_found && s_found_on == network && steady_clock::now() - s_found_at < FIND_PLACE_AGAIN) {
            return true;
        }
    }
    PsramString answer;
    const std::optional<WeatherPlace> place =
        WeatherDriver_Get(WEATHER_PLACE_URL, &answer) ? Weather_ReadPlace(answer) : std::nullopt;
    std::lock_guard<std::mutex> lock(s_mutex);
    if (*number != s_place_number) {
        return false;
    }
    s_place_failed = !place && !s_found;
    if (!place) {
        printf("Weather: the place of the internet connection was not found\n");  // Without the answer, which can name it
        return true;
    }
    if (s_found && !(*s_found == *place)) {
        Place_Changed();
        *number = s_place_number;
    }
    s_found = place;
    s_found_at = steady_clock::now();
    s_found_on = network;
    return true;
}

// The device has just joined this network. After a failure it is worth another try, and on another network the device may be
// somewhere else
static void Joined(const std::string& network) {
    const bool automatic = !Chosen();
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_schedule.Failed() || (automatic && s_found && s_found_on != network)) {
        s_schedule.AskNow(steady_clock::now());
    }
}

static void Ask_For_Report() {
    static std::string s_joined;  // The network, or empty without internet. Only for this task
    WifiStatus wifi = {};
    if (!Wifi_Now(&wifi) || wifi.state != WIFI_CONNECTED) {
        s_joined.clear();
        return;  // Quiet without internet
    }
    if (s_joined != wifi.name) {
        s_joined = wifi.name;
        Joined(s_joined);
    }
    uint32_t number = 0;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (steady_clock::now() < s_schedule.Due()) {
            return;
        }
        number = s_place_number;  // Before the place, so that a change after this is noticed
    }
    std::optional<WeatherPlace> place = Chosen();
    if (!place) {
        if (!Find_Place(wifi.name, &number)) {
            return;
        }
        std::lock_guard<std::mutex> lock(s_mutex);
        place = s_found;
    }
    std::optional<WeatherReport> report;
    PsramString answer;
    if (place && WeatherDriver_Get(Weather_ReportUrl(*place).c_str(), &answer)) {
        report = Weather_ReadReport(answer);
    }
    if (!report && !Is_Connected()) {
        return;  // The connection was lost meanwhile. That is no failure of the service, which is asked as soon as it is back
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    if (number != s_place_number) {
        return;  // The user chose another place meanwhile, which is asked for next
    }
    const auto now = steady_clock::now();
    s_schedule.Finished(report.has_value(), s_watched, now);
    if (report) {
        s_report = report;
        s_report_at = now;
    }
    printf("Weather: %s\n", report ? "updated" : "no answer, keeping the last one");
}

static void Weather_Run() {
    bool logged = false;
    while (true) {
        try {
            Look_For_City();
            Ask_For_Report();
            if (!logged && Weather_Get().state == WEATHER_READY) {
                logged = true;
                Service_LogMemory("after looking up the weather");
            }
        } catch (const std::bad_alloc&) {
            printf("Weather: too little memory\n");
            std::lock_guard<std::mutex> lock(s_mutex);
            s_schedule.Finished(false, false, steady_clock::now());
            if (s_search_state == WEATHER_SEARCHING && s_search.empty()) {
                s_search_state = WEATHER_NOT_ASKED;
            }
        }
        std::unique_lock<std::mutex> lock(s_mutex);
        s_wake.wait_for(lock, LOOK_EVERY, [] { return s_woken; });
        s_woken = false;
    }
}

bool Weather_Start() {
    // The lowest priority, because the encryption keeps the processor busy for a moment, and nothing here is in a hurry
    return Service_StartTaskInPsram("Weather", Weather_Run, 8192, 1);
}
