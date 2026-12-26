// Tests for the time zone service and the zones in the firmware, with a pretend lookup service, clock and settings store.
// See CMakeLists.txt for how to run them.
//
// The device's C library turns the rule of a zone into local time. MSVC's cannot read such rules, so Ahead_Of does here
// what that library does. On Linux the last test compares it with the C library for every rule in the firmware.
#include "ClockService.h"
#include "Events.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "TimeZoneData.h"
#include "TimeZoneDriver.h"
#include "TimeZoneSchedule.h"
#include "ui_events.h"  // The fake, without LVGL

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <variant>

using namespace std::chrono;
using namespace std::chrono_literals;

static std::atomic<int> s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

static time_t At(int year_number, unsigned month_number, unsigned day_number, int hour = 0, int minute = 0, int second = 0) {
    const sys_days date = year(year_number) / month(month_number) / day(day_number);
    return (time_t)(seconds(date.time_since_epoch()) + hours(hour) + minutes(minute) + seconds(second)).count();
}

// ---- The store, the clock, the lookup service and the C library ----

static std::mutex s_fake_mutex;
static std::map<std::string, std::variant<int32_t, std::string>> s_stored;
static std::string s_rule;               // TZ
static std::string s_answer;             // Empty: no answer
static std::atomic<int> s_lookups = 0;
static std::atomic<time_t> s_now = 0;    // 0: the time cannot be trusted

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

bool SettingsStore_Erase() {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    s_stored.clear();
    return true;
}
bool SettingsStore_EraseFlash() { return true; }

bool Clock_Now(time_t* utc) {
    const time_t now = s_now;
    if (now != 0) {
        *utc = now;
    }
    return now != 0;
}

bool TimeZoneDriver_Lookup(std::string* answer) {
    s_lookups++;
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    *answer = s_answer;
    return !s_answer.empty();
}

void TimeZoneDriver_SetRule(const char* rule) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    s_rule = rule;
}

static std::string Rule() {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    return s_rule;
}

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}

void Service_LogMemory(const char*) {}

// ---- What the C library of the device makes of a rule ----

struct Change {
    unsigned month, week, weekday;
    long time = 2 * 3600;
};

static bool Skip(const char*& at, char letter) {
    if (*at != letter) {
        return false;
    }
    at++;
    return true;
}

static long Number(const char*& at) {
    char* end = nullptr;
    const long number = strtol(at, &end, 10);
    CHECK(end != at && number >= 0);  // It cannot read a negative one
    at = end;
    return number;
}

static long Clock_Time(const char*& at) {
    long time = Number(at) * 3600;
    if (Skip(at, ':')) {
        time += Number(at) * 60;
    }
    return time;
}

static bool Name(const char*& at) {
    const char* const start = at;
    if (Skip(at, '<')) {
        while (*at != '\0' && *at != '>') {
            at++;
        }
        return Skip(at, '>');
    }
    while ((*at >= 'A' && *at <= 'Z') || (*at >= 'a' && *at <= 'z')) {
        at++;
    }
    return at - start >= 3;
}

// Seconds ahead of UTC, which is the opposite of how the rule has it
static long Offset(const char*& at) {
    const bool east = Skip(at, '-');
    if (!east) {
        Skip(at, '+');
    }
    const long offset = Clock_Time(at);
    return east ? offset : -offset;
}

static Change Read_Change(const char*& at) {
    Change change = {};
    CHECK(Skip(at, ',') && Skip(at, 'M'));
    change.month = (unsigned)Number(at);
    CHECK(Skip(at, '.'));
    change.week = (unsigned)Number(at);
    CHECK(Skip(at, '.'));
    change.weekday = (unsigned)Number(at);
    if (Skip(at, '/')) {
        change.time = Clock_Time(at);
    }
    return change;
}

static time_t Moment(int year_number, const Change& change, long ahead) {
    const auto in_month = year(year_number) / month(change.month);
    const sys_days date = change.week == 5 ? sys_days(in_month / weekday(change.weekday)[last])
                                           : sys_days(in_month / weekday(change.weekday)[change.week]);
    return (time_t)(seconds(date.time_since_epoch()).count() + change.time - ahead);
}

static long Ahead_Of(const std::string& rule, time_t utc) {
    if (rule.empty()) {
        return 0;
    }
    const char* at = rule.c_str();
    CHECK(Name(at));
    const long standard = Offset(at);
    if (*at == '\0') {
        return standard;
    }
    CHECK(Name(at));
    const long saving = *at == ',' ? standard + 3600 : Offset(at);
    const Change begins = Read_Change(at);
    const Change ends = Read_Change(at);
    CHECK(*at == '\0');
    const int year_number = (int)year_month_day(floor<days>(sys_seconds(seconds(utc)))).year();
    const time_t first = Moment(year_number, begins, standard);
    const time_t second = Moment(year_number, ends, saving);
    const bool saves = first < second ? utc >= first && utc < second : utc >= first || utc < second;
    return saves ? saving : standard;
}

static std::string Format(time_t local) {
    const sys_seconds at{seconds(local)};
    const year_month_day date(floor<days>(at));
    const hh_mm_ss<seconds> clock(at - floor<days>(at));
    char text[32];
    snprintf(text, sizeof(text), "%04d-%02u-%02u %02d:%02d:%02d", (int)date.year(), (unsigned)date.month(),
             (unsigned)date.day(), (int)clock.hours().count(), (int)clock.minutes().count(), (int)clock.seconds().count());
    return text;
}

// ---- The zones ----

struct Case {
    const char* zone;
    time_t utc;
    const char* local;
};

// From what zic makes of tzdata 2026f
static void Local_time_is_right_around_the_changes() {
    const Case CASES[] = {
        // With daylight saving, and the second before and at each change
        {"America/New_York", At(2027, 3, 14, 6, 59, 59), "2027-03-14 01:59:59"},
        {"America/New_York", At(2027, 3, 14, 7), "2027-03-14 03:00:00"},
        {"America/New_York", At(2027, 11, 7, 5, 59, 59), "2027-11-07 01:59:59"},
        {"America/New_York", At(2027, 11, 7, 6), "2027-11-07 01:00:00"},
        {"Europe/London", At(2027, 3, 28, 0, 59, 59), "2027-03-28 00:59:59"},
        {"Europe/London", At(2027, 3, 28, 1), "2027-03-28 02:00:00"},
        {"Europe/London", At(2027, 10, 31, 0, 59, 59), "2027-10-31 01:59:59"},
        {"Europe/London", At(2027, 10, 31, 1), "2027-10-31 01:00:00"},
        {"Europe/Dublin", At(2027, 3, 28, 1), "2027-03-28 02:00:00"},  // Its rule saves time in winter
        {"Europe/Dublin", At(2027, 10, 31, 1), "2027-10-31 01:00:00"},
        {"Australia/Sydney", At(2027, 4, 3, 15, 59, 59), "2027-04-04 02:59:59"},  // South: over the new year
        {"Australia/Sydney", At(2027, 4, 3, 16), "2027-04-04 02:00:00"},
        {"Australia/Sydney", At(2027, 10, 2, 15, 59, 59), "2027-10-03 01:59:59"},
        {"Australia/Sydney", At(2027, 10, 2, 16), "2027-10-03 03:00:00"},
        {"America/Santiago", At(2027, 4, 4, 2, 59, 59), "2027-04-03 23:59:59"},
        {"America/Santiago", At(2027, 4, 4, 3), "2027-04-03 23:00:00"},
        {"America/Santiago", At(2027, 9, 5, 4), "2027-09-05 01:00:00"},
        // Half and quarter hours, with daylight saving
        {"Australia/Adelaide", At(2027, 4, 3, 16, 29, 59), "2027-04-04 02:59:59"},
        {"Australia/Adelaide", At(2027, 4, 3, 16, 30), "2027-04-04 02:00:00"},
        {"Australia/Adelaide", At(2027, 10, 2, 16, 30), "2027-10-03 03:00:00"},
        {"America/St_Johns", At(2027, 3, 14, 5, 29, 59), "2027-03-14 01:59:59"},
        {"America/St_Johns", At(2027, 3, 14, 5, 30), "2027-03-14 03:00:00"},
        {"America/St_Johns", At(2027, 11, 7, 4, 30), "2027-11-07 01:00:00"},
        {"Australia/Lord_Howe", At(2027, 4, 3, 15), "2027-04-04 01:30:00"},  // Saves half an hour
        {"Australia/Lord_Howe", At(2027, 10, 2, 15, 29, 59), "2027-10-03 01:59:59"},
        {"Australia/Lord_Howe", At(2027, 10, 2, 15, 30), "2027-10-03 02:30:00"},
        {"Pacific/Chatham", At(2027, 4, 3, 14), "2027-04-04 02:45:00"},
        {"Pacific/Chatham", At(2027, 9, 25, 14), "2027-09-26 03:45:00"},
        // Without daylight saving
        {"Asia/Kolkata", At(2027, 1, 15, 12), "2027-01-15 17:30:00"},
        {"Asia/Kolkata", At(2027, 7, 15, 12), "2027-07-15 17:30:00"},
        {"Asia/Kathmandu", At(2027, 7, 15, 12), "2027-07-15 17:45:00"},
        {"Asia/Tokyo", At(2027, 3, 14, 12), "2027-03-14 21:00:00"},
        {"America/Phoenix", At(2027, 7, 15, 12), "2027-07-15 05:00:00"},
        // Changed in 2026: no more clock changes
        {"America/Edmonton", At(2027, 1, 15, 12), "2027-01-15 06:00:00"},
        {"America/Edmonton", At(2027, 3, 14, 9), "2027-03-14 03:00:00"},
        {"America/Edmonton", At(2027, 11, 7, 8), "2027-11-07 02:00:00"},
        {"America/Inuvik", At(2027, 1, 15, 12), "2027-01-15 06:00:00"},
        {"America/Yellowknife", At(2027, 1, 15, 12), "2027-01-15 06:00:00"},
        {"America/Vancouver", At(2027, 1, 15, 12), "2027-01-15 05:00:00"},
        {"America/Winnipeg", At(2027, 1, 15, 12), "2027-01-15 07:00:00"},
        {"Africa/Casablanca", At(2027, 1, 15, 12), "2027-01-15 12:00:00"},
        // Zones that one rule cannot describe: Cuba stays on summer time until November 2027
        {"America/Havana", At(2026, 12, 25, 12), "2026-12-25 08:00:00"},
        {"America/Havana", At(2027, 3, 14, 4, 59, 59), "2027-03-14 00:59:59"},
        {"America/Havana", At(2027, 3, 14, 5), "2027-03-14 01:00:00"},
        {"America/Havana", At(2027, 11, 7, 4, 59, 59), "2027-11-07 00:59:59"},
        {"America/Havana", At(2027, 11, 7, 5), "2027-11-07 00:00:00"},
        {"America/Havana", At(2028, 1, 15, 12), "2028-01-15 07:00:00"},
        {"America/Nuuk", At(2027, 3, 28, 0, 59, 59), "2027-03-27 22:59:59"},  // The device cannot read its rule
        {"America/Nuuk", At(2027, 3, 28, 1), "2027-03-28 00:00:00"},
        {"America/Nuuk", At(2027, 10, 31, 1), "2027-10-30 23:00:00"},
        {"America/Nuuk", At(2040, 3, 25, 1), "2040-03-25 00:00:00"},
        {"Asia/Gaza", At(2027, 3, 26, 23, 59, 59), "2027-03-27 01:59:59"},
        {"Asia/Gaza", At(2027, 3, 27), "2027-03-27 03:00:00"},
        {"Asia/Gaza", At(2027, 10, 29, 23), "2027-10-30 01:00:00"},
        {"Asia/Gaza", At(2040, 9, 1), "2040-09-01 02:00:00"},  // Back for a few weeks in the summer
        {"Asia/Gaza", At(2040, 10, 20), "2040-10-20 03:00:00"},
    };
    for (const Case& test : CASES) {
        s_now = test.utc;
        CHECK(TimeZone_Set(test.zone));
        const std::string local = Format(test.utc + Ahead_Of(Rule(), test.utc));
        if (local != test.local) {
            printf("  %s: %s, not %s (rule %s)\n", test.zone, local.c_str(), test.local, Rule().c_str());
            s_failures++;
        }
        const std::string told = Format(test.utc + TimeZone_SecondsAhead(test.zone, test.utc));
        if (told != test.local) {
            printf("  %s: told %s, not %s\n", test.zone, told.c_str(), test.local);
            s_failures++;
        }
    }
    s_now = 0;
}

static void The_list_has_each_region_and_city() {
    std::set<std::string> zones;
    for (int region = 0; region < TIMEZONE_REGION_COUNT; region++) {
        CHECK(TimeZone_RegionName((TimeZoneRegion)region)[0] != '\0');
        const auto cities = TimeZone_Cities((TimeZoneRegion)region);
        // TimezoneScreen has them in one list of 64 px rows, and LVGL's coordinates end at 8191
        CHECK(!cities.empty() && cities.size() <= 120);
        for (const TimeZoneCity& city : cities) {
            CHECK(city.region == region && zones.insert(city.zone).second);
            CHECK(TimeZone_City(city.zone) == &city);
        }
    }
    CHECK(zones.size() == TIME_ZONE_CITIES.size());  // So each region is in one piece

    // The city that TimezoneScreen names for each region
    const char* const SHOWN[TIMEZONE_REGION_COUNT][2] = {
        {"America/New_York", "New York"}, {"America/Sao_Paulo", "S\303\243o Paulo"}, {"Europe/London", "London"},
        {"Africa/Cairo", "Cairo"}, {"Asia/Tokyo", "Tokyo"}, {"Australia/Sydney", "Sydney"}, {"Pacific/Auckland", "Auckland"},
    };
    for (int region = 0; region < TIMEZONE_REGION_COUNT; region++) {
        const TimeZoneCity* const city = TimeZone_City(SHOWN[region][0]);
        CHECK(city != nullptr && city->region == region && strcmp(city->city, SHOWN[region][1]) == 0);
    }
    CHECK(TimeZone_City("Asia/Calcutta") == TimeZone_City("Asia/Kolkata"));
    CHECK(TimeZone_City("Etc/UTC") == nullptr && TimeZone_City("Mars/Olympus") == nullptr && TimeZone_City("") == nullptr);
}

static void Every_name_and_rule_can_be_used() {
    for (size_t i = 0; i < TIME_ZONE_NAMES.size(); i++) {
        const TimeZoneName& zone = TIME_ZONE_NAMES[i];
        CHECK(i == 0 || strcmp(TIME_ZONE_NAMES[i - 1].name, zone.name) < 0);  // Otherwise it is not found
        CHECK(strlen(zone.name) <= 64);
        CHECK(TimeZone_Set(zone.name));
        Ahead_Of(zone.rules->rule, At(2030, 6, 1));
        for (uint16_t change = 0; change < zone.rules->change_count; change++) {
            CHECK(change == 0 || zone.rules->changes[change - 1].until < zone.rules->changes[change].until);
            Ahead_Of(zone.rules->changes[change].rule, At(2030, 6, 1));
        }
    }
    CHECK(!TimeZone_Set("Mars/Olympus") && !TimeZone_Set(""));
}

#ifdef __linux__
static void It_reads_the_rules_as_the_c_library_does() {
    std::set<std::string> rules;
    for (const TimeZoneName& zone : TIME_ZONE_NAMES) {
        rules.insert(zone.rules->rule);
        for (uint16_t change = 0; change < zone.rules->change_count; change++) {
            rules.insert(zone.rules->changes[change].rule);
        }
    }
    for (const std::string& rule : rules) {
        setenv("TZ", rule.c_str(), 1);
        tzset();
        for (time_t utc = At(2027, 1, 1, 0, 7); utc < At(2031, 1, 1); utc += 15 * 60) {
            struct tm local = {};
            localtime_r(&utc, &local);
            if (local.tm_gmtoff != Ahead_Of(rule, utc)) {
                printf("  %s at %lld: %ld, the C library says %ld\n", rule.c_str(), (long long)utc, Ahead_Of(rule, utc),
                       local.tm_gmtoff);
                s_failures++;
                break;
            }
        }
    }
}
#endif

// For the times that TimezoneScreen shows, while TZ is another zone
static void The_time_in_any_zone_follows_its_rule() {
    std::map<std::string, const char*> zones;  // One zone of each rule
    for (const TimeZoneName& zone : TIME_ZONE_NAMES) {
        if (zone.rules->change_count == 0) {
            zones.emplace(zone.rules->rule, zone.name);
        }
    }
    CHECK(zones.size() > 50);
    for (const auto& [rule, name] : zones) {
        for (time_t utc = At(2027, 1, 1, 0, 7); utc < At(2029, 1, 1); utc += 15 * 60) {
            if (TimeZone_SecondsAhead(name, utc) != Ahead_Of(rule, utc)) {
                printf("  %s at %lld: %ld, not %ld\n", rule.c_str(), (long long)utc,
                       (long)TimeZone_SecondsAhead(name, utc), Ahead_Of(rule, utc));
                s_failures++;
                break;
            }
        }
    }
    CHECK(TimeZone_SecondsAhead("Mars/Olympus", At(2027, 1, 1)) == 0 && TimeZone_SecondsAhead("", At(2027, 1, 1)) == 0);
}

// ---- When it is looked up ----

static void It_is_looked_up_seldom_and_retried() {
    TimeZoneSchedule schedule;
    const TimeZoneSchedule::Time start = steady_clock::now();
    CHECK(schedule.Due() <= start);  // After the first connection
    schedule.Finished(true, start);
    CHECK(schedule.Due() == start + 24h);
    auto now = start + 24h;
    for (const minutes wait : {1min, 2min, 4min, 8min, 16min, 32min, 60min, 60min}) {
        schedule.Finished(false, now);
        CHECK(schedule.Due() == now + wait);
        now += wait;
    }
    schedule.Finished(true, now);
    CHECK(schedule.Due() == now + 24h);
    schedule.LookUpNow(now);
    CHECK(schedule.Due() == now);
    schedule.Finished(false, now);
    CHECK(schedule.Due() == now + 1min);
}

// ---- The service. In this order: it cannot be started again, as the device can ----

static void Set_Wifi(WifiState state) {
    Event event = {EVENT_WIFI, {}};
    event.wifi.state = state;
    Events_Publish(event);
}

static void Wait() {
    std::this_thread::sleep_for(700ms);
}

static void Answer(const std::string& answer) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    s_answer = answer;
}

static std::string Zone_Answer(const char* zone) {
    return std::string("{\"success\":true,\"timezone\":{\"id\":\"") + zone + "\"}}";
}

static bool Choice_Is(bool automatic, const char* zone) {
    const TimeZoneChoice choice = TimeZone_Get();
    return choice.automatic == automatic && choice.zone == zone;
}

static std::string Stored(const char* key) {
    std::string value;
    SettingsStore_Read(key, &value);
    return value;
}

static void It_looks_up_after_connecting() {
    CHECK(TimeZone_Start());
    Set_Wifi(WIFI_CONNECTING);
    Wait();
    CHECK(s_lookups == 0 && Choice_Is(true, "") && Rule() == "");

    Answer(Zone_Answer("Europe\\/Paris"));  // As some answers write a /
    Set_Wifi(WIFI_CONNECTED);
    Wait();
    CHECK(s_lookups == 1 && Choice_Is(true, "Europe/Paris") && Rule() == "CET-1CEST,M3.5.0,M10.5.0/3");
    CHECK(Settings_Save() && Stored("zone_found") == "Europe/Paris");

    // Not again for a day, also not after reconnecting
    Set_Wifi(WIFI_CONNECTING);
    Wait();
    Set_Wifi(WIFI_CONNECTED);
    Wait();
    CHECK(s_lookups == 1);
}

static void A_zone_set_by_hand_wins() {
    CHECK(TimeZone_Set("Asia/Tokyo"));
    CHECK(Choice_Is(false, "Asia/Tokyo") && Rule() == "JST-9");  // At once
    CHECK(Settings_Save() && Stored("time_zone") == "Asia/Tokyo");
    // Also over what a lookup that was still going on may bring
    CHECK(SETTING_ZONE_FOUND.Set("America/New_York"));
    Answer(Zone_Answer("Europe/Paris"));
    Set_Wifi(WIFI_CONNECTING);
    Set_Wifi(WIFI_CONNECTED);
    Wait();
    CHECK(s_lookups == 1 && Choice_Is(false, "Asia/Tokyo") && Rule() == "JST-9");
}

static void The_last_zone_is_kept_if_the_lookup_fails() {
    const std::string BAD[] = {
        "",  // No answer at all
        "<html>502 Bad Gateway</html>",
        "{\"success\":false,\"message\":\"Reserved range\"}",
        "{\"success\":true}",
        "{\"success\":true,\"timezone\":{\"id\":\"Europ",
        Zone_Answer("Mars/Olympus"),
    };
    int lookups = s_lookups;
    for (const std::string& answer : BAD) {
        CHECK(TimeZone_Set("Asia/Tokyo"));
        Wait();
        Answer(answer);
        TimeZone_SetAutomatic();  // Which looks it up again
        Wait();
        CHECK(s_lookups == ++lookups);
        CHECK(Choice_Is(true, "America/New_York") && Rule() == "EST5EDT,M3.2.0,M11.1.0");
    }
    CHECK(Settings_Save() && Stored("zone_found") == "America/New_York" && Stored("time_zone") == "");

    CHECK(TimeZone_Set("Asia/Tokyo"));
    Wait();
    Answer(Zone_Answer("Asia/Calcutta"));
    TimeZone_SetAutomatic();
    Wait();
    CHECK(Choice_Is(true, "Asia/Kolkata") && Rule() == "IST-5:30");  // By the name in the list
}

// A rule that ends is replaced on time, without a network
static void A_change_that_the_rule_cannot_say_happens() {
    Set_Wifi(WIFI_DISCONNECTED);
    s_now = At(2027, 3, 14, 4, 59);
    CHECK(TimeZone_Set("America/Havana"));
    Wait();
    CHECK(Rule() == "<-04>4");
    s_now = At(2027, 3, 14, 5);
    Event event = {EVENT_CLOCK_CHANGE, {}};
    event.clock_change = {false, true, false};
    Events_Publish(event);  // As the clock does every minute
    Wait();
    CHECK(Rule() == "CST5CDT,M3.2.0/0,M11.1.0/1");
}

// ---- What TimezoneScreen is told, in main/impl/ui_zones.cpp ----

static std::string Time_Of(int region, int city) {
    char text[16];
    ui_event_zone_time(region, city, text, sizeof(text));
    return text;
}

static int City_Number(int region, const char* name) {
    for (int city = 0; city < ui_event_zone_count(region); city++) {
        if (strcmp(ui_event_zone_city(region, city), name) == 0) {
            return city;
        }
    }
    return -1;
}

// After the tests above, so that Kolkata was found
static void The_screen_is_told_the_choice_and_the_times() {
    CHECK(UI_ZONE_REGIONS == TIMEZONE_REGION_COUNT);
    CHECK(strcmp(ui_event_zone_region(TIMEZONE_ASIA), "Asia") == 0 && strcmp(ui_event_zone_region(-1), "") == 0);
    CHECK(strcmp(ui_event_zone_region(UI_ZONE_REGIONS), "") == 0 && ui_event_zone_count(UI_ZONE_REGIONS) == 0);
    s_now = At(2027, 1, 15, 12);

    // Chosen by hand. The zone that was found is still told
    const int tokyo = City_Number(TIMEZONE_ASIA, "Tokyo");
    ui_event_set_zone(TIMEZONE_ASIA, tokyo);
    ui_zone_choice_t choice = {};
    ui_event_zone_choice(&choice);
    CHECK(!choice.automatic && choice.region == TIMEZONE_ASIA && choice.city == tokyo);
    CHECK(choice.found_city != nullptr && strcmp(choice.found_city, "Kolkata") == 0);
    CHECK(Time_Of(TIMEZONE_ASIA, tokyo) == "9:00 PM" && Time_Of(-1, -1) == "5:30 PM");
    SETTING_HOUR_24.Set(true);
    CHECK(Time_Of(TIMEZONE_ASIA, tokyo) == "21:00" && Time_Of(-1, -1) == "17:30");
    SETTING_HOUR_24.Set(false);
    s_now = At(2027, 1, 15, 15);
    CHECK(Time_Of(TIMEZONE_ASIA, tokyo) == "12:00 AM");
    s_now = At(2027, 1, 15, 3, 5);
    CHECK(Time_Of(TIMEZONE_ASIA, tokyo) == "12:05 PM");

    // Cities that are not there change nothing
    ui_event_set_zone(TIMEZONE_ASIA, 1000);
    ui_event_set_zone(UI_ZONE_REGIONS, 0);
    CHECK(Choice_Is(false, "Asia/Tokyo"));
    CHECK(Time_Of(TIMEZONE_ASIA, 1000) == "--:--" && strcmp(ui_event_zone_city(TIMEZONE_ASIA, -1), "") == 0);
    s_now = 0;  // The time cannot be trusted
    CHECK(Time_Of(TIMEZONE_ASIA, tokyo) == "--:--" && Time_Of(-1, -1) == "--:--");

    ui_event_set_zone(-1, -1);
    ui_event_zone_choice(&choice);
    CHECK(choice.automatic && choice.region == -1 && choice.city == -1 && Choice_Is(true, "Asia/Kolkata"));
}

// After a restart, with what was stored before it
static void It_has_the_zone_at_once_after_a_restart(const char* chosen, bool automatic, const char* zone) {
    s_stored["time_zone"] = std::string(chosen);
    s_stored["zone_found"] = std::string("Europe/Paris");
    CHECK(Settings_Start() && TimeZone_Start());
    CHECK(Choice_Is(automatic, zone) && !Rule().empty());  // Before Wi-Fi connects
    Answer("");
    Set_Wifi(WIFI_CONNECTED);
    Wait();
    CHECK(s_lookups == (automatic ? 1 : 0) && Choice_Is(automatic, zone));
}

int main(int argc, char** argv) {
    g_started = true;  // From here on locks work, see refusing_mutex.h
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "restart") {
        It_has_the_zone_at_once_after_a_restart("Asia/Tokyo", false, "Asia/Tokyo");
    } else if (mode == "restart_automatic") {
        // A zone that this firmware does not know, as after going back to older firmware, counts as automatic
        It_has_the_zone_at_once_after_a_restart("Mars/Olympus", true, "Europe/Paris");
    } else {
        Local_time_is_right_around_the_changes();
        The_list_has_each_region_and_city();
        Every_name_and_rule_can_be_used();
        The_time_in_any_zone_follows_its_rule();
#ifdef __linux__
        It_reads_the_rules_as_the_c_library_does();
#endif
        It_is_looked_up_seldom_and_retried();

        Settings_Reset();  // Forgets what the tests above chose
        Settings_Save();
        It_looks_up_after_connecting();
        A_zone_set_by_hand_wins();
        The_last_zone_is_kept_if_the_lookup_fails();
        A_change_that_the_rule_cannot_say_happens();
        The_screen_is_told_the_choice_and_the_times();
    }
    printf("%s: %d failures\n", s_failures == 0 ? "passed" : "FAILED", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The task still runs
}
