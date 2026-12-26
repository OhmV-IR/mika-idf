// The tz database as it is in the firmware, in main/impl/TimeZoneData.cpp. For TimeZoneService.cpp and its tests only,
// everything else uses TimeZoneService.h.
#pragma once
#include <cstdint>
#include <span>

#include "TimeZoneService.h"

struct TimeZoneChange {
    uint32_t until;    // In seconds since 1970
    const char* rule;  // Counts before that
};

struct TimeZoneRules {
    const char* rule;  // As the TZ variable of the C library has it
    // What counts before that, where one rule cannot say it: in order, and the first that has not ended counts
    const TimeZoneChange* changes;
    uint16_t change_count;
};

struct TimeZoneName {
    const char* name;
    const TimeZoneRules* rules;
    const char* listed;  // The name of its city in TIME_ZONE_CITIES, or nullptr
};

extern const char* const TIME_ZONE_DATABASE;  // The release, such as 2026f
extern const std::span<const TimeZoneName> TIME_ZONE_NAMES;    // In the order of strcmp
extern const std::span<const TimeZoneCity> TIME_ZONE_CITIES;  // By region, then by city
