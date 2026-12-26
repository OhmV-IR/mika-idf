// The time that ClockSettingsScreen shows, and setting it by hand, see main/ui/ui_events.h. Runs on the UI task, so nothing
// here may wait.
#include "ui_events.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include "ClockService.h"
#include "LocalTime.h"
#include "Messages.h"
#include "TimeZoneService.h"

using std::chrono::sys_days;

static constexpr int64_t DAY = 24 * 60 * 60;

// What the local clock shows at this date, in seconds since 1970 as if it were UTC
static int64_t Wall(int year, int month, int day, int hour, int minute, int second) {
    const sys_days date = std::chrono::year(year) / month / day;
    return date.time_since_epoch().count() * DAY + hour * 3600 + minute * 60 + second;
}

// With the rules of the zone in use as they count at that date, which TZ does not have: it follows the present
static void Set(int64_t wall) {
    const std::string zone = TimeZone_Get().zone;
    time_t now = 0;
    const std::optional<time_t> near = Clock_Now(&now) ? std::optional<time_t>(now) : std::nullopt;
    const time_t utc = LocalTime_ToUtc(
        wall, [&zone](time_t at) { return TimeZone_SecondsAhead(zone, at); }, near);
    if (!Clock_Set(utc, zone.empty())) {
        Message_Show("Time not set", "The clock can be set from 2026 to 2099.");
    }
}

bool ui_event_clock_now(ui_date_time_t* time) {
    time_t utc = 0;
    if (!Clock_Now(&utc)) {
        return false;
    }
    const struct tm local = Clock_ToLocal(utc);
    *time = {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min};
    return true;
}

void ui_event_set_time(const ui_date_time_t* time) {
    Set(Wall(time->year, time->month, time->day, time->hour, time->minute, 0));
}

void ui_event_set_date(int year, int month, int day) {
    time_t utc = 0;
    if (!Clock_Now(&utc)) {
        return;  // There is no time of day to keep. The screen then asks for one, and uses ui_event_set_time
    }
    const struct tm local = Clock_ToLocal(utc);
    Set(Wall(year, month, day, local.tm_hour, local.tm_min, local.tm_sec));
}
