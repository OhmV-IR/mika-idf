#include "TimeZoneService.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "ClockService.h"
#include "Events.h"
#include "LocalTime.h"
#include "Services.h"
#include "Settings.h"
#include "TimeZoneData.h"
#include "TimeZoneDriver.h"
#include "TimeZoneSchedule.h"

using std::chrono::steady_clock;

static EventInbox s_inbox("Time zone", {EVENT_WIFI, EVENT_SETTING, EVENT_CLOCK_CHANGE});

#if CONFIG_MIKA_TIME_ZONE_LOOKUP
enum Lookup { LOOKUP_IDLE, LOOKUP_RUNNING, LOOKUP_FOUND, LOOKUP_FAILED };
static std::atomic<Lookup> s_lookup = LOOKUP_IDLE;
#endif

// Held while setting the rule
static std::mutex s_mutex;
static const char* s_rule = "";  // What TZ was set to last

// ---- The zones ----

static const TimeZoneName* Find(const std::string& name) {
    const auto found = std::lower_bound(TIME_ZONE_NAMES.begin(), TIME_ZONE_NAMES.end(), name,
        [](const TimeZoneName& zone, const std::string& wanted) { return strcmp(zone.name, wanted.c_str()) < 0; });
    return found != TIME_ZONE_NAMES.end() && name == found->name ? &*found : nullptr;
}

const char* TimeZone_RegionName(TimeZoneRegion region) {
    static const char* const NAMES[TIMEZONE_REGION_COUNT] = {
        "North America", "South America", "Europe", "Africa", "Asia", "Australia", "Pacific",
    };
    return region < TIMEZONE_REGION_COUNT ? NAMES[region] : "";
}

std::span<const TimeZoneCity> TimeZone_Cities(TimeZoneRegion region) {
    const auto first = std::find_if(TIME_ZONE_CITIES.begin(), TIME_ZONE_CITIES.end(),
                                    [region](const TimeZoneCity& city) { return city.region == region; });
    const auto last = std::find_if(first, TIME_ZONE_CITIES.end(),
                                   [region](const TimeZoneCity& city) { return city.region != region; });
    return {first, last};
}

const TimeZoneCity* TimeZone_City(const std::string& name) {
    const TimeZoneName* const zone = Find(name);
    if (zone == nullptr || zone->listed == nullptr) {
        return nullptr;
    }
    for (const TimeZoneCity& city : TIME_ZONE_CITIES) {
        if (strcmp(city.zone, zone->listed) == 0) {
            return &city;
        }
    }
    return nullptr;
}

// ---- The choice ----

// The one chosen by hand, otherwise the one found last. nullptr if there is neither
static const TimeZoneName* In_Use() {
    const TimeZoneName* const chosen = Find(SETTING_TIME_ZONE.Get());
    return chosen != nullptr ? chosen : Find(SETTING_ZONE_FOUND.Get());
}

// What TZ must be for a zone at a moment
static const char* Rule_At(const TimeZoneName& zone, time_t utc) {
    for (uint16_t i = 0; i < zone.rules->change_count; i++) {
        if ((int64_t)utc < (int64_t)zone.rules->changes[i].until) {
            return zone.rules->changes[i].rule;
        }
    }
    return zone.rules->rule;
}

// Also true if the chosen one is unknown, for example after going back to older firmware
static bool Is_Automatic() {
    return Find(SETTING_TIME_ZONE.Get()) == nullptr;
}

// Sets TZ to the rule of the zone in use, as it counts now
static void Apply() {
    std::lock_guard<std::mutex> lock(s_mutex);
    const TimeZoneName* const zone = In_Use();
    const char* rule = "";
    if (zone != nullptr) {
        time_t now = 0;
        Clock_Now(&now);  // Without the time, the first entry. It is set again once the time is known
        rule = Rule_At(*zone, now);
    }
    if (strcmp(rule, s_rule) != 0) {
        s_rule = rule;
        TimeZoneDriver_SetRule(rule);
    }
    if (zone != nullptr) {
        // A time set by hand while there was no zone is what the user's clock showed. Now it can be told in UTC
        Clock_GiveZone([name = std::string(zone->name)](time_t wall) {
            return LocalTime_ToUtc(
                wall, [&name](time_t at) { return TimeZone_SecondsAhead(name, at); }, std::nullopt);
        });
    }
}

// By the name in TimeZone_Cities if it has one. Empty for nullptr
static std::string Name_Of(const TimeZoneName* zone) {
    if (zone == nullptr) {
        return "";
    }
    return zone->listed != nullptr ? zone->listed : zone->name;
}

TimeZoneChoice TimeZone_Get() {
    return {Is_Automatic(), Name_Of(In_Use()), Name_Of(Find(SETTING_ZONE_FOUND.Get()))};
}

bool TimeZone_Set(const std::string& zone) {
    if (Find(zone) == nullptr || !SETTING_TIME_ZONE.Set(zone)) {
        return false;
    }
    Apply();
    return true;
}

void TimeZone_SetAutomatic() {
    SETTING_TIME_ZONE.Set("");
    Apply();
}

// ---- The time in any zone ----
// The C library only knows the zone of TZ, so this reads the rules as that does, such as EST5EDT,M3.2.0,M11.1.0. The
// zones in the firmware change their clocks in no other form than M<month>.<week>.<weekday>.

static void Skip_Name(const char*& at) {
    if (*at == '<') {
        at = strchr(at, '>') + 1;
    } else {
        while (isalpha((unsigned char)*at)) {
            at++;
        }
    }
}

// [+|-]hours[:minutes[:seconds]], in seconds
static int32_t Read_Time(const char*& at) {
    const bool minus = *at == '-';
    if (*at == '-' || *at == '+') {
        at++;
    }
    int32_t seconds = 0;
    for (int32_t unit = 3600; unit > 0; unit /= 60) {
        char* end = nullptr;
        seconds += (int32_t)strtol(at, &end, 10) * unit;
        at = end;
        if (*at != ':') {
            break;
        }
        at++;
    }
    return minus ? -seconds : seconds;
}

// The moment of a change in a year, in seconds since 1970 of the local time before it
static int64_t Read_Change(const char*& at, int year) {
    char* end = nullptr;
    const unsigned month = strtoul(at + 2, &end, 10);  // After ",M"
    const unsigned week = strtoul(end + 1, &end, 10);  // 5 is the last
    const unsigned weekday = strtoul(end + 1, &end, 10);
    at = end;
    int32_t time = 2 * 3600;
    if (*at == '/') {
        at++;
        time = Read_Time(at);
    }
    const auto in_month = std::chrono::year(year) / std::chrono::month(month);
    const std::chrono::weekday day(weekday);
    const std::chrono::sys_days date = week == 5 ? std::chrono::sys_days(in_month / day[std::chrono::last])
                                                 : std::chrono::sys_days(in_month / day[week]);
    return std::chrono::duration_cast<std::chrono::seconds>(date.time_since_epoch()).count() + time;
}

bool TimeZone_Knows(const std::string& name) {
    return Find(name) != nullptr;
}

int32_t TimeZone_SecondsAhead(const std::string& name, time_t utc) {
    const TimeZoneName* const zone = Find(name);
    if (zone == nullptr) {
        return 0;
    }
    const char* at = Rule_At(*zone, utc);
    Skip_Name(at);
    const int32_t standard = -Read_Time(at);  // The rule has the opposite sign
    if (*at == '\0') {
        return standard;
    }
    Skip_Name(at);
    const int32_t saving = *at == ',' ? standard + 3600 : -Read_Time(at);
    const std::chrono::sys_seconds now{std::chrono::seconds(utc)};
    const int year = (int)std::chrono::year_month_day(std::chrono::floor<std::chrono::days>(now)).year();
    const int64_t begins = Read_Change(at, year) - standard;
    const int64_t ends = Read_Change(at, year) - saving;
    // South of the equator, summer is over the new year
    const bool saves = begins < ends ? utc >= begins && utc < ends : utc >= begins || utc < ends;
    return saves ? saving : standard;
}

// ---- The lookup ----

#if CONFIG_MIKA_TIME_ZONE_LOOKUP
// The zone in an answer such as {"success":true,"timezone":{"id":"Europe\/Paris"}}. Empty if it has none
static std::string Zone_In(const std::string& answer) {
    std::string compact;
    for (const char letter : answer) {
        if (strchr(" \t\r\n\\", letter) == nullptr) {  // None of these are in the name of a zone
            compact += letter;
        }
    }
    static constexpr char BEFORE[] = "\"timezone\":{\"id\":\"";
    const size_t start = compact.find(BEFORE);
    if (compact.find("\"success\":true") == std::string::npos || start == std::string::npos) {
        return "";
    }
    const size_t name = start + sizeof(BEFORE) - 1;
    const size_t end = compact.find('"', name);
    return end == std::string::npos ? "" : compact.substr(name, end - name);
}

// In a task of its own, because the encrypted connection needs much stack
static void Lookup_Run() {
    std::string answer;
    const std::string name = TimeZoneDriver_Lookup(&answer) ? Zone_In(answer) : "";
    const bool found = Find(name) != nullptr && SETTING_ZONE_FOUND.Set(name);
    if (found) {
        Apply();
        printf("Time zone: found %s\n", name.c_str());
    } else {
        // Not the answer itself, which can name the address
        printf("Time zone: the lookup failed%s, keeping the last one\n", name.empty() ? "" : " with an unknown zone");
    }
    Service_LogMemory("after looking up the time zone");
    s_lookup = found ? LOOKUP_FOUND : LOOKUP_FAILED;
}
#endif

// ---- The task ----

#if CONFIG_MIKA_TIME_ZONE_LOOKUP
static bool Is_Connected() {
    Event event;
    return Events_Latest(EVENT_WIFI, &event) && event.wifi.state == WIFI_CONNECTED;
}

static void TimeZone_Run() {
    TimeZoneSchedule schedule;
    bool was_automatic = true;
    while (true) {
        Apply();
        const auto now = steady_clock::now();
        const Lookup lookup = s_lookup;
        if (lookup == LOOKUP_FOUND || lookup == LOOKUP_FAILED) {
            schedule.Finished(lookup == LOOKUP_FOUND, now);
            s_lookup = LOOKUP_IDLE;
        }
        const bool automatic = Is_Automatic();
        if (automatic && !was_automatic) {
            schedule.LookUpNow(now);
        }
        was_automatic = automatic;

        const bool wanted = automatic && Is_Connected();
        if (wanted && s_lookup == LOOKUP_IDLE && now >= schedule.Due()) {
            s_lookup = LOOKUP_RUNNING;
            if (!Service_StartTask("Zone lookup", Lookup_Run, 8192)) {
                printf("Time zone: too little memory to look it up\n");
                s_lookup = LOOKUP_FAILED;
            }
        }

        uint32_t wait_ms = EVENT_WAIT_FOREVER;
        if (s_lookup != LOOKUP_IDLE) {
            wait_ms = 500;  // Until it is done
        } else if (wanted) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(schedule.Due() - now);
            wait_ms = static_cast<uint32_t>(std::max<std::chrono::milliseconds::rep>(left.count(), 0));
        }
        Event event;
        s_inbox.Receive(&event, wait_ms);  // The event only wakes it: all of the above looks at how things are now
    }
}
#else
static void TimeZone_Run() {
    while (true) {
        Apply();
        Event event;
        s_inbox.Receive(&event, EVENT_WAIT_FOREVER);  // For another choice, or another rule from today on
    }
}
#endif

bool TimeZone_Start() {
    printf("Time zone: rules from tzdata %s\n", TIME_ZONE_DATABASE);
    Apply();  // Before the first time is shown
    return Service_StartTaskInPsram("Time zone", TimeZone_Run);
}
