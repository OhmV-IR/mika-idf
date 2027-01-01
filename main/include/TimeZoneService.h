/**
 * The time zone: found from the address of the internet connection, or chosen by hand. It sets the TZ variable of the C
 * library, which everything that shows local time follows, see ClockService.h.
 *
 * Automatic is the default. The zone is looked up after the first connection since the start, then once a day. If that
 * fails, the last one is kept, and it is tried again after a minute, and then less and less often. A zone that was
 * chosen by hand always wins, and then nothing is looked up. Both the choice and the last zone that was found survive a
 * restart. Until there is a zone, local time is UTC. Firmware without CONFIG_MIKA_TIME_ZONE_LOOKUP never looks: automatic
 * then only keeps the last one that older firmware found. A time set by hand then stays on screen when a zone comes.
 *
 * The daylight saving rules of all zones are part of the firmware, so changes happen on time without a network.
 * tools/timezones/make_zones.py says how to update them.
 *
 * Zones have the names of the tz database, such as America/New_York. EVENT_SETTING tells when the choice or the zone
 * that was found changed, and then TimeZone_Get has the new answer.
 *
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 */
#pragma once
#include <cstdint>
#include <ctime>
#include <span>
#include <string>

bool TimeZone_Start();

enum TimeZoneRegion : uint8_t {
    TIMEZONE_NORTH_AMERICA,
    TIMEZONE_SOUTH_AMERICA,
    TIMEZONE_EUROPE,
    TIMEZONE_AFRICA,
    TIMEZONE_ASIA,
    TIMEZONE_AUSTRALIA,
    TIMEZONE_PACIFIC,
    TIMEZONE_REGION_COUNT
};

struct TimeZoneCity {
    const char* zone;
    const char* city;  // To show, such as New York
    TimeZoneRegion region;
};

const char* TimeZone_RegionName(TimeZoneRegion region);  // Such as North America

// The zones of a region that can be chosen, in the alphabetical order of their cities
std::span<const TimeZoneCity> TimeZone_Cities(TimeZoneRegion region);

// The listed city of a zone, also by another of its names, such as Asia/Calcutta. nullptr if it has none, as Etc/UTC
const TimeZoneCity* TimeZone_City(const std::string& zone);

struct TimeZoneChoice {
    bool automatic;    // Otherwise chosen by hand
    std::string zone;  // The one in use, by the name in TimeZone_Cities if it has one. Empty if none is known yet
    // The one that was found last, also while another is chosen by hand, which is when nothing is looked up. Named like
    // zone. Empty if none has been found
    std::string found;
};

TimeZoneChoice TimeZone_Get();

// Chooses a zone by hand. False, and nothing changes, if the firmware does not know it.
bool TimeZone_Set(const std::string& zone);

// Goes back to the zone that is found from the internet, and looks it up again soon.
void TimeZone_SetAutomatic();

// How many seconds local time in a zone is ahead of UTC at a moment, to show the time there. TZ stays as it is. 0 for a
// zone that the firmware does not know.
int32_t TimeZone_SecondsAhead(const std::string& zone, time_t utc);
bool TimeZone_Knows(const std::string& zone);
