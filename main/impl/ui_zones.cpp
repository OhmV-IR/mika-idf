// The time zones that TimezoneScreen shows and chooses, see main/ui/ui_events.h. Runs on the UI task, so nothing here may
// wait.
#include "ui_events.h"

#include <cstdio>

#include "ClockService.h"
#include "Settings.h"
#include "TimeZoneService.h"

// nullptr if there is no such city
static const TimeZoneCity* City(int region, int city) {
    if (region < 0 || region >= TIMEZONE_REGION_COUNT) {
        return nullptr;
    }
    const auto cities = TimeZone_Cities((TimeZoneRegion)region);
    return city >= 0 && (size_t)city < cities.size() ? &cities[city] : nullptr;
}

const char* ui_event_zone_region(int region) {
    return region >= 0 && region < TIMEZONE_REGION_COUNT ? TimeZone_RegionName((TimeZoneRegion)region) : "";
}

int ui_event_zone_count(int region) {
    if (region < 0 || region >= TIMEZONE_REGION_COUNT) {
        return 0;
    }
    return (int)TimeZone_Cities((TimeZoneRegion)region).size();
}

const char* ui_event_zone_city(int region, int city) {
    const TimeZoneCity* const found = City(region, city);
    return found != nullptr ? found->city : "";
}

void ui_event_zone_choice(ui_zone_choice_t* choice) {
    const TimeZoneChoice zone = TimeZone_Get();
    const TimeZoneCity* const found = TimeZone_City(zone.found);
    *choice = {zone.automatic, -1, -1, found != nullptr ? found->city : nullptr};
    const TimeZoneCity* const chosen = zone.automatic ? nullptr : TimeZone_City(zone.zone);
    if (chosen != nullptr) {
        choice->region = chosen->region;
        choice->city = (int)(chosen - TimeZone_Cities(chosen->region).data());
    }
}

void ui_event_zone_time(int region, int city, char* text, size_t size) {
    const TimeZoneCity* const listed = City(region, city);
    const std::string zone = region < 0 ? TimeZone_Get().found : listed != nullptr ? listed->zone : "";
    time_t now = 0;
    if (zone.empty() || !Clock_Now(&now)) {
        snprintf(text, size, "--:--");
        return;
    }
    const int minutes = (int)((now + TimeZone_SecondsAhead(zone, now)) % 86400 / 60);
    const int hour = minutes / 60;
    const int minute = minutes % 60;
    if (SETTING_HOUR_24.Get()) {
        snprintf(text, size, "%d:%02d", hour, minute);
    } else {
        snprintf(text, size, "%d:%02d %s", hour % 12 != 0 ? hour % 12 : 12, minute, hour < 12 ? "AM" : "PM");
    }
}

void ui_event_set_zone(int region, int city) {
    if (region < 0) {
        TimeZone_SetAutomatic();
        return;
    }
    const TimeZoneCity* const chosen = City(region, city);
    if (chosen != nullptr) {
        TimeZone_Set(chosen->zone);
    }
}
