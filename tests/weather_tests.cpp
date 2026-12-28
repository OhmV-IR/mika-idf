// Tests for the weather: what the services answer, and the service, with pretend services on the internet and a pretend
// settings store. A minute is 10 ms here, see ASK_MINUTE_MS. See CMakeLists.txt for how to run them.
//
// The answers are made after the documentation of Open-Meteo and ipwhois.io, in main/impl/WeatherLogic.cpp's words.
#include "AskSchedule.h"
#include "Events.h"
#include "JsonRead.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "WeatherDriver.h"
#include "WeatherLogic.h"
#include "WeatherService.h"
#include "ui_events.h"  // The fake, without LVGL

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <variant>
#include <vector>

using namespace std::chrono_literals;
using std::chrono::steady_clock;

static std::atomic<int> s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- The settings store ----

static std::mutex s_fake_mutex;
static std::map<std::string, std::variant<int32_t, std::string>> s_stored;

bool SettingsStore_Open() { return true; }

template <typename T>
static bool Read(const char* key, T* value) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    const auto found = s_stored.find(key);
    if (found == s_stored.end() || !std::holds_alternative<T>(found->second)) {
        return false;
    }
    *value = std::get<T>(found->second);
    return true;
}

bool SettingsStore_Read(const char* key, int32_t* value) { return Read(key, value); }
bool SettingsStore_Read(const char* key, std::string* value) { return Read(key, value); }
bool SettingsStore_Write(const char* key, int32_t value) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    s_stored[key] = value;
    return true;
}
bool SettingsStore_Write(const char* key, const std::string& value) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    s_stored[key] = value;
    return true;
}
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}
bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    CHECK(priority == 1);  // It gives way to everything that makes sound
    return Service_StartTask(name, run, stack_bytes, priority);
}
void Service_LogMemory(const char*) {}

// ---- The services on the internet ----

static std::string Report(double degrees, int code, int day) {
    char text[400];
    snprintf(text, sizeof(text),
             "{\"latitude\":49.25,\"longitude\":-123.125,\"generationtime_ms\":0.03,\"utc_offset_seconds\":0,\"timezone\":\"GMT\","
             "\"elevation\":44.0,\"current_units\":{\"time\":\"iso8601\",\"interval\":\"seconds\",\"temperature_2m\":\"\\u00b0C\","
             "\"weather_code\":\"wmo code\",\"is_day\":\"\"},\"current\":{\"time\":\"2026-12-27T22:45\",\"interval\":900,"
             "\"temperature_2m\":%.1f,\"weather_code\":%d,\"is_day\":%d}}",
             degrees, code, day);
    return text;
}

static const std::string VANCOUVER = R"({"success":true,"city":"Vancouver","latitude":49.2827291,"longitude":-123.1207375})";
static const std::string MONTREAL = R"({"success":true,"city":"Montr\u00e9al","latitude":45.5016889,"longitude":-73.567256})";
static const std::string CITIES =
    R"({"results":[{"id":6173331,"name":"Vancouver","latitude":49.24966,"longitude":-123.11934,"elevation":70.0,)"
    R"("feature_code":"PPLA2","country_code":"CA","timezone":"America/Vancouver","population":600000,)"
    R"("postcodes":["V5K","V5L [x]","}"],"country_id":6251999,"country":"Canada","admin1":"British Columbia"},)"
    R"({"id":5814616,"name":"Vancouver","latitude":45.63873,"longitude":-122.66149,"country":"United States","admin1":"Washington"},)"
    R"({"id":1,"name":"","latitude":1,"longitude":1},{"id":2,"name":"Nowhere"},)"
    R"({"id":1850147,"name":"Tokyo","latitude":35.6895,"longitude":139.69171,"country":"Japan"}],"generationtime_ms":0.7})";
static const std::string NO_CITIES = R"({"generationtime_ms":0.5})";

// What each answers. Empty: no answer
static std::string s_place, s_report, s_cities;
static std::vector<std::string> s_asked;  // Every address
static std::function<void()> s_meanwhile;  // Happens while the next request is under way

bool WeatherDriver_Get(const char* url, PsramString* answer) {
    std::function<void()> meanwhile;
    std::string text;
    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_asked.push_back(url);
        const std::string address = url;
        CHECK(address.rfind("https://", 0) == 0);
        text = address.find("ipwho.is") != std::string::npos    ? s_place
               : address.find("geocoding") != std::string::npos ? s_cities
                                                                : s_report;
        meanwhile.swap(s_meanwhile);
    }
    if (meanwhile) {
        meanwhile();
    }
    answer->assign(text.data(), text.size());
    return !text.empty();
}

static void Answer(const std::string& place, const std::string& report) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    s_place = place;
    s_report = report;
}

static int Asked(const char* part = "") {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    int count = 0;
    for (const std::string& url : s_asked) {
        count += url.find(part) != std::string::npos ? 1 : 0;
    }
    return count;
}

static std::string Last_Asked() {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    return s_asked.empty() ? "" : s_asked.back();
}

static void Wifi(WifiState state, const char* name = "Home") {
    Event event = {EVENT_WIFI, {}};
    event.wifi.state = state;
    snprintf(event.wifi.name, sizeof(event.wifi.name), "%s", state == WIFI_DISCONNECTED ? "" : name);
    Events_Publish(event);
}

static bool Wait_Until(const std::function<bool()>& condition, std::chrono::milliseconds longest = 3000ms) {
    const auto until = steady_clock::now() + longest;
    while (!condition()) {
        if (steady_clock::now() > until) {
            return false;
        }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

static ui_weather_t Shown() {
    ui_weather_t weather;
    ui_event_weather_now(&weather);
    return weather;
}

static bool Shows(int degrees) {
    const ui_weather_t weather = Shown();
    return weather.state == UI_WEATHER_READY && weather.degrees == degrees;
}

// ---- JSON ----

static std::string Member(const std::string& object, const char* name) {
    std::string_view value;
    return Json_Member(object, name, &value) ? std::string(value) : "(none)";
}

static void Values_are_found_in_JSON() {
    CHECK(Member(R"({"a":1,"b":"x"})", "a") == "1");
    CHECK(Member(R"( { "a" : 1.5 , "b" : "x" } )", "a") == "1.5");
    CHECK(Member(R"({"a":{"b":1},"b":[2,{"b":3}]})", "b") == R"([2,{"b":3}])");  // Not the one inside
    CHECK(Member(R"({"a":"}\"b\":{","b":2})", "b") == "2");                      // Brackets and quotes in a text
    CHECK(Member(R"({"a":"\\","b":2})", "b") == "2");
    CHECK(Member(R"({"a":[],"b":{}})", "b") == "{}");
    CHECK(Member(R"({"a":null})", "a") == "null");
    CHECK(Member("{}", "a") == "(none)");
    CHECK(Member(R"({"ab":1})", "a") == "(none)");

    std::vector<std::string> values;
    const auto keep = [&values](std::string_view value) { values.emplace_back(value); return values.size() < 3; };
    CHECK(Json_Each(R"([1, "a,b" ,[2,3]])", keep) && values == std::vector<std::string>({"1", "\"a,b\"", "[2,3]"}));
    values.clear();
    CHECK(Json_Each("[1,2,3,4,5]", keep) && values.size() == 3);  // Until it has enough
    values.clear();
    CHECK(Json_Each(" [ ] ", keep) && values.empty());
    CHECK(!Json_Each("{}", keep) && !Json_Each("", keep));
    CHECK(!Json_Each("[1,2", keep) && values.size() == 1);  // Cut off: what was whole is there. The 2 may be a 20

    std::string text;
    CHECK(Json_Text(R"("Montr\u00e9al \/ \"x\"")", &text) && text == "Montr\xC3\xA9" "al / \"x\"");
    CHECK(Json_Text(R"("\ud83d\ude00\u20ac")", &text) && text == "\xF0\x9F\x98\x80\xE2\x82\xAC");
    CHECK(Json_Text(R"("a\tb\nc\u0000")", &text) && text == "a b c ");
    CHECK(Json_Text(R"("\ud83dx")", &text) && text == "\xEF\xBF\xBDx");
    CHECK(!Json_Text("12", &text) && !Json_Text("\"", &text) && !Json_Text(R"("\u12")", &text) && !Json_Text(R"("\x")", &text));

    double number = 0;
    CHECK(Json_Number("-12.5", &number) && number == -12.5);
    CHECK(Json_Number("1e2", &number) && number == 100);
    CHECK(!Json_Number("\"1\"", &number) && !Json_Number("", &number) && !Json_Number("1e999", &number) &&
          !Json_Number("null", &number) && !Json_Number("nan", &number) && !Json_Number("1x", &number));
}

// Every answer cut off everywhere, and with any one letter changed
static void Broken_answers_do_no_harm() {
    WeatherPlace cities[WEATHER_MOST_CITIES];
    const std::string answers[] = {VANCOUVER, MONTREAL, CITIES, NO_CITIES, Report(-3.4, 61, 1)};
    const auto read = [&cities](const std::string& text) {
        // In memory of exactly that size, so that a tool for memory errors notices a read beyond it
        const std::vector<char> exact(text.begin(), text.end());
        const std::string_view view(exact.data(), exact.size());
        Weather_ReadPlace(view);
        Weather_ReadReport(view);
        return Weather_ReadCities(view, cities, WEATHER_MOST_CITIES);
    };
    for (const std::string& answer : answers) {
        for (size_t length = 0; length < answer.size(); length++) {
            const std::string cut = answer.substr(0, length);
            CHECK(read(cut) <= 3);
            CHECK(!Weather_ReadReport(cut) || cut.find("is_day\":1") != std::string::npos);
            for (const char letter : {'"', '{', '}', '[', ']', '\\', ',', ':', '\0', '9'}) {
                std::string changed = answer;
                changed[length] = letter;
                read(changed);
            }
        }
    }
    CHECK(read("") == -1 && read("<html>Bad gateway</html>") == -1 && read("{\"error\":true,\"reason\":\"x\"}") == -1);
    std::string deep(100000, '[');  // Levels cost no stack
    CHECK(read("{\"results\":" + deep) == -1);
}

// ---- What the answers mean ----

static void The_place_of_the_connection_is_read() {
    const std::optional<WeatherPlace> place = Weather_ReadPlace(VANCOUVER);
    CHECK(place && strcmp(place->name, "Vancouver") == 0 && place->latitude == 4928 && place->longitude == -12312);
    const std::optional<WeatherPlace> accents = Weather_ReadPlace(MONTREAL);
    CHECK(accents && strcmp(accents->name, "Montr\xC3\xA9" "al") == 0);
    CHECK(!Weather_ReadPlace(R"({"success":false,"message":"Reserved range"})"));
    CHECK(!Weather_ReadPlace(R"({"success":true,"city":"X","latitude":91,"longitude":0})"));
    const std::optional<WeatherPlace> no_city = Weather_ReadPlace(R"({"success":true,"city":"","latitude":1,"longitude":2})");
    CHECK(no_city && strcmp(no_city->name, "Here") == 0);
}

static void Cities_are_read() {
    WeatherPlace cities[WEATHER_MOST_CITIES];
    CHECK(Weather_ReadCities(CITIES, cities, WEATHER_MOST_CITIES) == 3);
    CHECK(strcmp(cities[0].name, "Vancouver") == 0 && strcmp(cities[0].detail, "British Columbia, Canada") == 0);
    CHECK(cities[0].latitude == 4925 && cities[0].longitude == -12312);
    CHECK(strcmp(cities[1].detail, "Washington, United States") == 0);
    CHECK(strcmp(cities[2].name, "Tokyo") == 0 && strcmp(cities[2].detail, "Japan") == 0);  // Without a region
    CHECK(Weather_ReadCities(CITIES, cities, 1) == 1);
    CHECK(Weather_ReadCities(NO_CITIES, cities, WEATHER_MOST_CITIES) == 0);

    std::string long_name;
    for (int i = 0; i < 40; i++) {
        long_name += "\xC3\xA9";
    }
    CHECK(Weather_ReadCities("{\"results\":[{\"name\":\"" + long_name + "\",\"latitude\":1,\"longitude\":1}]}", cities, 1) == 1);
    CHECK(strlen(cities[0].name) == 62);  // 63 bytes fit, but not half a letter
}

static void Addresses_ask_for_what_is_meant() {
    CHECK(Weather_SearchUrl("  ") == "" && Weather_SearchUrl("") == "");
    const std::string url = Weather_SearchUrl(" St. John's, NL&x=1 ");
    CHECK(url.substr(url.find("name=")) == "name=St.%20John%27s%2C%20NL%26x%3D1");
    const std::string report = Weather_ReportUrl({"X", "", -5, -12312});
    CHECK(report.find("latitude=-0.05&longitude=-123.12&") != std::string::npos);
}

static void A_place_survives_as_text() {
    const WeatherPlace place = {"St. John's", "Newfoundland and Labrador, Canada", 4756, -5271};
    const std::optional<WeatherPlace> back = Weather_PlaceFromText(Weather_PlaceToText(place));
    CHECK(back && *back == place);
    const WeatherPlace bare = {"X", "", -9000, 18000};
    const std::optional<WeatherPlace> bare_back = Weather_PlaceFromText(Weather_PlaceToText(bare));
    CHECK(bare_back && *bare_back == bare);
    for (const char* wrong : {"", "x", "1\t2\t\tdetail", "1\t2\tname", "a\t2\tname\tx", "1\t\tname\tx", "\t2\tname\tx",
                              "9001\t2\tname\tx", "1\t18001\tname\tx", "1 \t2\tname\tx"}) {
        CHECK(!Weather_PlaceFromText(wrong));
    }
    WeatherPlace full = {"", "", -9000, -18000};
    memset(full.name, 'W', sizeof(full.name) - 1);
    memset(full.detail, 'W', sizeof(full.detail) - 1);
    const std::string text = Weather_PlaceToText(full);
    CHECK(text.size() <= WEATHER_PLACE_TEXT && Weather_PlaceFromText(text) && *Weather_PlaceFromText(text) == full);
    CHECK(SETTING_WEATHER_PLACE.Set(text));  // The longest fits
    SETTING_WEATHER_PLACE.Set("");
}

static void The_weather_is_read() {
    const std::optional<WeatherReport> report = Weather_ReadReport(Report(-3.4, 73, 0));
    CHECK(report && report->tenths == -34 && report->code == 73 && !report->day);
    CHECK(!Weather_ReadReport(Report(300, 73, 0)) && !Weather_ReadReport("{\"current\":{\"temperature_2m\":null}}"));
    for (int code = 0; code < 256; code++) {
        const WeatherWords words = Weather_Describe(code);
        CHECK(strlen(words.text) > 0 && strlen(words.text) <= 18);
    }
    CHECK(Weather_Describe(0).sky == WEATHER_CLEAR && Weather_Describe(2).sky == WEATHER_PARTLY_CLOUDY);
    CHECK(Weather_Describe(61).sky == WEATHER_RAIN && Weather_Describe(86).sky == WEATHER_SNOW);
    CHECK(Weather_Describe(99).sky == WEATHER_THUNDER && Weather_Describe(45).sky == WEATHER_FOG);
    CHECK(Weather_Degrees(86, false) == 9 && Weather_Degrees(86, true) == 47);
    CHECK(Weather_Degrees(-4, false) == 0 && Weather_Degrees(-400, true) == -40 && Weather_Degrees(-178, true) == 0);
}

static void It_is_asked_every_half_hour_and_less_often_after_failures() {
    using Minutes = AskMinutes;
    AskSchedule schedule;
    const steady_clock::time_point start(std::chrono::hours(1));
    CHECK(schedule.Due() <= start && !schedule.Failed());
    schedule.Finished(true, false, start);
    CHECK(schedule.Due() == start + Minutes(30));
    for (const int wait : {1, 2, 4, 8, 16, 30, 30}) {
        schedule.Finished(false, false, start);
        CHECK(schedule.Due() == start + Minutes(wait) && schedule.Failed());
    }
    schedule.Finished(false, true, start);  // The user looks
    CHECK(schedule.Due() == start + Minutes(1));
    schedule.AskNow(start);
    CHECK(schedule.Due() == start && schedule.Failed());
    schedule.Finished(true, false, start);
    CHECK(schedule.Due() == start + Minutes(30) && !schedule.Failed());
}

// ---- The service ----

static void Without_internet_it_is_quiet() {
    Answer(VANCOUVER, Report(8.6, 61, 1));
    CHECK(Shown().state == UI_WEATHER_NO_WIFI);  // Before Wi-Fi said anything
    CHECK(Weather_Start());
    std::this_thread::sleep_for(50ms);
    Wifi(WIFI_CONNECTING);
    CHECK(Shown().state == UI_WEATHER_LOADING);
    Wifi(WIFI_FAILED);
    CHECK(Shown().state == UI_WEATHER_NO_WIFI);
    std::this_thread::sleep_for(50ms);
    CHECK(Asked() == 0);
}

static void The_weather_of_the_connections_town_comes() {
    Wifi(WIFI_CONNECTED);
    CHECK(Wait_Until([] { return Shows(9); }));
    const ui_weather_t weather = Shown();
    CHECK(strcmp(weather.place, "Vancouver") == 0 && strcmp(weather.text, "Light rain") == 0);
    CHECK(weather.sky == UI_SKY_RAIN && !weather.night && !weather.freezing && weather.connected && !weather.late);
    CHECK(Asked("ipwho.is") == 1 && Asked("api.open-meteo.com/v1/forecast?latitude=49.28&longitude=-123.12&") == 1);
    ui_event_set_fahrenheit(true);
    CHECK(Shows(47) && !Shown().freezing);
    ui_event_set_fahrenheit(false);
}

static void It_is_updated_every_half_hour() {
    Answer(VANCOUVER, Report(-0.4, 71, 0));
    const int before = Asked("forecast");
    const auto start = steady_clock::now();
    CHECK(Wait_Until([] { return Shows(0); }));
    CHECK(Shown().night && Shown().freezing && Shown().sky == UI_SKY_SNOW);
    CHECK(Wait_Until([before] { return Asked("forecast") >= before + 4; }));
    const auto took = steady_clock::now() - start;
    CHECK(took > 850ms);  // Three times 300 ms and a part. No upper limit, because a busy PC is slow
    CHECK(Asked("ipwho.is") == 1);  // The town is not looked for each time
}

static void Without_internet_the_last_weather_gets_old() {
    Wifi(WIFI_DISCONNECTED);
    std::this_thread::sleep_for(30ms);
    const int asked = Asked();
    CHECK(Shown().state == UI_WEATHER_READY && !Shown().connected);
    CHECK(Wait_Until([] { return Shown().late; }));
    const ui_weather_t weather = Shown();
    CHECK(weather.age_minutes >= 45 && weather.degrees == 0);
    CHECK(Asked() == asked);

    // After a day, which is 14.4 s here, it is not shown any more
    CHECK(Wait_Until([] { return Shown().state == UI_WEATHER_NO_WIFI; }, 20000ms));
    CHECK(Asked() == asked);
    Answer(MONTREAL, Report(-12, 2, 0));
    Wifi(WIFI_CONNECTED, "Hotel");  // Elsewhere, so the town is looked for again
    CHECK(Wait_Until([] { return Shows(-12); }));
    CHECK(strcmp(Shown().place, "Montr\xC3\xA9" "al") == 0);
}

// Runs something that has to be quick up to 5 times, because a busy PC can hold up any one of them
static bool Is_Quick(const std::function<bool()>& attempt) {
    for (int i = 0; i < 5; i++) {
        if (attempt()) {
            return true;
        }
    }
    return false;
}

// Right after a report, so that the next one is only due in half an hour, which is 300 ms here
static void Wait_For_A_Report() {
    const int before = Asked("forecast");
    CHECK(Wait_Until([before] { return Asked("forecast") > before; }));
}

static void Joining_another_network_asks_at_once() {
    CHECK(Is_Quick([] {
        Answer(MONTREAL, Report(-12, 2, 0));
        Wifi(WIFI_CONNECTED, "Hotel");
        CHECK(Wait_Until([] { return Shows(-12); }));
        Wait_For_A_Report();
        const auto start = steady_clock::now();
        Wifi(WIFI_DISCONNECTED);
        std::this_thread::sleep_for(20ms);
        Answer(VANCOUVER, Report(20, 0, 1));
        Wifi(WIFI_CONNECTED, "Home");
        CHECK(Wait_Until([] { return Shows(20); }));
        CHECK(strcmp(Shown().place, "Vancouver") == 0);
        return steady_clock::now() - start < 200ms;
    }));
    // On the same one again nothing is due
    CHECK(Is_Quick([] {
        Wait_For_A_Report();
        const int asked = Asked();
        Wifi(WIFI_DISCONNECTED);
        std::this_thread::sleep_for(20ms);
        Wifi(WIFI_CONNECTED, "Home");
        std::this_thread::sleep_for(50ms);
        return Asked() == asked;
    }));
    // Unless the last try failed. After five of them the next is only due 16 minutes later, which is 160 ms here
    CHECK(Is_Quick([] {
        Answer(VANCOUVER, Report(20, 0, 1));
        Wait_For_A_Report();
        Answer(VANCOUVER, "");
        const int before = Asked("forecast");
        CHECK(Wait_Until([before] { return Asked("forecast") >= before + 5; }));
        const auto start = steady_clock::now();
        Wifi(WIFI_DISCONNECTED);
        std::this_thread::sleep_for(20ms);
        Wifi(WIFI_CONNECTED, "Home");
        Wait_For_A_Report();
        return steady_clock::now() - start < 100ms;
    }));
    Answer(MONTREAL, Report(-12, 2, 0));
    Wifi(WIFI_CONNECTED, "Hotel");
    CHECK(Wait_Until([] { return Shows(-12); }));
}

static void A_silent_service_is_asked_again() {
    // With a weather that is there, it stays
    Answer(MONTREAL, "");
    const int before = Asked("forecast");
    CHECK(Wait_Until([before] { return Asked("forecast") >= before + 3; }));
    CHECK(Shows(-12));
    // At another place there is none
    Answer("", "");
    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_cities = CITIES;
    }
    ui_event_city_search("Vancouver");
    CHECK(Wait_Until([] { return ui_event_city_state() == UI_CITIES_FOUND; }));
    CHECK(ui_event_city_choose(0));
    CHECK(Shown().state == UI_WEATHER_LOADING || Shown().state == UI_WEATHER_NO_ANSWER);
    CHECK(Wait_Until([] { return Shown().state == UI_WEATHER_NO_ANSWER; }));
    // Looking at it asks at once, and then every minute
    std::this_thread::sleep_for(400ms);  // By now it waits longer from one try to the next
    ui_event_weather_watch(true);
    const int watched = Asked("forecast");
    CHECK(Wait_Until([watched] { return Asked("forecast") >= watched + 5; }, 250ms));
    Answer(MONTREAL, Report(7, 3, 1));
    CHECK(Wait_Until([] { return Shows(7); }));
    ui_event_weather_watch(false);
}

static void A_place_that_is_not_found_is_said() {
    ui_weather_place_t place;
    ui_event_weather_place(&place);
    CHECK(!place.automatic && strcmp(place.chosen.name, "Vancouver") == 0 &&
          strcmp(place.chosen.detail, "British Columbia, Canada") == 0);
    CHECK(strcmp(place.found, "Montr\xC3\xA9" "al") == 0);  // Kept, also while another is chosen
    ui_event_weather_automatic();
    ui_event_weather_place(&place);
    CHECK(place.automatic);
    CHECK(Wait_Until([] { return Shows(7) && strcmp(Shown().place, "Montr\xC3\xA9" "al") == 0; }));
    // On another network, if the town cannot be found, the last one stays
    Answer("", Report(6, 3, 1));
    Wifi(WIFI_CONNECTED, "Cafe");
    CHECK(Wait_Until([] { return Shows(6); }));
    CHECK(strcmp(Shown().place, "Montr\xC3\xA9" "al") == 0);
}

static void Cities_can_be_looked_for_and_chosen() {
    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_cities = NO_CITIES;
    }
    ui_event_city_search("Atlantis");
    CHECK(Wait_Until([] { return ui_event_city_state() == UI_CITIES_NONE; }) && ui_event_city_count() == 0);
    ui_event_city_search("  ");
    CHECK(ui_event_city_state() == UI_CITIES_NONE);
    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_cities = "";
    }
    ui_event_city_search("Tokyo");
    CHECK(Wait_Until([] { return ui_event_city_state() == UI_CITIES_NO_ANSWER; }));

    // The user looks for something else while the answer to the first is on its way
    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_cities = CITIES;
        s_meanwhile = [] {
            std::lock_guard<std::mutex> cities_lock(s_fake_mutex);
            s_cities = NO_CITIES;
        };
    }
    const int before = Asked("geocoding");
    ui_event_city_search("First");
    CHECK(Wait_Until([before] { return Asked("geocoding") > before; }));
    ui_event_city_search("Second");
    CHECK(Wait_Until([] { return ui_event_city_state() != UI_CITIES_SEARCHING; }));
    CHECK(Asked("name=Second") == 1);

    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_cities = CITIES;
    }
    ui_event_city_search("Vancouver");
    CHECK(Wait_Until([] { return ui_event_city_state() == UI_CITIES_FOUND; }) && ui_event_city_count() == 3);
    ui_city_t city;
    CHECK(ui_event_city(1, &city) && strcmp(city.detail, "Washington, United States") == 0);
    CHECK(!ui_event_city(3, &city) && !ui_event_city(-1, &city) && !ui_event_city_choose(3));

    // Chosen while the weather of the old place is on its way: that is not shown as the new one's
    Answer("", Report(6, 3, 1));
    std::atomic<bool> chosen = false;
    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_meanwhile = [&chosen] {
            {
                std::lock_guard<std::mutex> report_lock(s_fake_mutex);
                s_report = "";
            }
            CHECK(ui_event_city_choose(2));
            chosen = true;
        };
    }
    CHECK(Wait_Until([&chosen] { return chosen.load(); }));
    CHECK(Wait_Until([] { return Last_Asked().find("latitude=35.69&longitude=139.69") != std::string::npos; }));
    CHECK(Shown().state != UI_WEATHER_READY && strcmp(Shown().place, "Tokyo") == 0);
    Answer("", Report(15, 0, 1));
    ui_event_weather_watch(true);
    CHECK(Wait_Until([] { return Shows(15); }));
    ui_event_weather_watch(false);

    Wifi(WIFI_DISCONNECTED);
    ui_event_city_search("Tokyo");
    CHECK(Wait_Until([] { return ui_event_city_state() == UI_CITIES_NO_ANSWER; }));
    CHECK(Shows(15));  // The place stays
}

static void Too_little_memory_is_no_disaster() {
    Wifi(WIFI_CONNECTED, "Cafe");
    g_psram_limit = g_psram_bytes + 100;
    ui_event_city_search("Vancouver");
    CHECK(Wait_Until([] { return ui_event_city_state() == UI_CITIES_NO_ANSWER; }));
    g_psram_limit = SIZE_MAX;
    ui_event_city_search("Vancouver");
    CHECK(Wait_Until([] { return ui_event_city_state() == UI_CITIES_FOUND; }));
}

// The chosen city, and Fahrenheit, are there again. The device never found its own town
static void After_a_restart(bool automatic) {
    if (!automatic) {
        s_stored["weather_place"] = std::string("3569\t13969\tTokyo\tJapan");
        s_stored["fahrenheit"] = (int32_t)1;
    }
    CHECK(Settings_Start());
    CHECK(Weather_Start());
    Answer("", automatic ? "" : Report(15, 0, 1));
    Wifi(WIFI_CONNECTED);
    if (automatic) {
        CHECK(Wait_Until([] { return Shown().state == UI_WEATHER_NO_PLACE; }));
        CHECK(Asked("forecast") == 0 && Shown().place[0] == '\0');
        Answer(VANCOUVER, Report(3, 0, 1));
        CHECK(Wait_Until([] { return Shows(3); }));
        return;
    }
    CHECK(Wait_Until([] { return Shows(59); }));
    CHECK(strcmp(Shown().place, "Tokyo") == 0 && Asked("ipwho.is") == 0);  // Nobody is told where it is
}

int main(int argc, char** argv) {
    g_started = true;
    const std::string part = argc > 1 ? argv[1] : "";
    if (part == "restart") {
        After_a_restart(false);
    } else if (part == "no_place") {
        After_a_restart(true);
    } else {
        Values_are_found_in_JSON();
        Broken_answers_do_no_harm();
        The_place_of_the_connection_is_read();
        Cities_are_read();
        Addresses_ask_for_what_is_meant();
        The_weather_is_read();
        CHECK(Settings_Start());
        A_place_survives_as_text();
        It_is_asked_every_half_hour_and_less_often_after_failures();
        Without_internet_it_is_quiet();
        The_weather_of_the_connections_town_comes();
        It_is_updated_every_half_hour();
        Without_internet_the_last_weather_gets_old();
        Joining_another_network_asks_at_once();
        A_silent_service_is_asked_again();
        A_place_that_is_not_found_is_said();
        Cities_can_be_looked_for_and_chosen();
        Too_little_memory_is_no_disaster();
    }
    printf(s_failures == 0 ? "All weather tests passed\n" : "%d weather checks failed\n", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The service's thread still runs
}
