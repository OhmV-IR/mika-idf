// What CalendarScreen and the clock ask for, see main/ui/ui_events.h. Runs on the UI task, so nothing here may wait.
#include "ui_events.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "CalendarService.h"
#include "ClockService.h"
#include "LocalDay.h"
#include "Settings.h"

using std::chrono::days;
using std::chrono::sys_days;

static ui_calendar_state_t State_Shown(CalendarState state) {
    switch (state) {
        case CALENDAR_READY:
            return UI_CALENDAR_READY;
        case CALENDAR_NOT_SET_UP:
            return UI_CALENDAR_NOT_SET_UP;
        case CALENDAR_NO_WIFI:
            return UI_CALENDAR_NO_WIFI;
        case CALENDAR_BAD_LINK:
            return UI_CALENDAR_BAD_LINK;
        case CALENDAR_NO_ANSWER:
            return UI_CALENDAR_NO_ANSWER;
        default:
            return UI_CALENDAR_LOADING;
    }
}

static ui_event_show_t Show_Shown(CalendarShow show) {
    switch (show) {
        case CALENDAR_NEXT:
            return UI_EVENT_NEXT;
        case CALENDAR_NOW:
            return UI_EVENT_NOW;
        case CALENDAR_WHOLE_DAY:
            return UI_EVENT_WHOLE_DAY;
        default:
            return UI_EVENT_NOTHING_TODAY;
    }
}

static ui_date_time_t Local(int64_t utc) {
    const struct tm local = Clock_ToLocal(static_cast<time_t>(utc));
    return {local.tm_year + 1900, local.tm_mon + 1, local.tm_mday, local.tm_hour, local.tm_min};
}

void ui_event_calendar_now(ui_calendar_t* calendar) {
    const CalendarInfo info = Calendar_Get();
    *calendar = {};
    calendar->state = State_Shown(info.state);
    if (info.state != CALENDAR_READY) {
        return;
    }
    calendar->show = Show_Shown(info.show);
    calendar->hour_24 = SETTING_HOUR_24.Get();
    snprintf(calendar->name, sizeof(calendar->name), "%s", info.event.name);
    if (info.show == CALENDAR_NEXT || info.show == CALENDAR_NOW) {
        calendar->start = Local(info.event.start);
        calendar->end = Local(info.event.end);
        const int64_t seconds = (info.show == CALENDAR_NOW ? info.event.end : info.event.start) - info.now;
        calendar->minutes = static_cast<uint32_t>(std::max<int64_t>((seconds + 59) / 60, 1));
    }
    calendar->more_whole_days = std::max(info.whole_days - 1, 0);
    calendar->has_then = info.has_then;
    if (info.has_then) {
        snprintf(calendar->then_name, sizeof(calendar->then_name), "%s", info.then.name);
        calendar->then_whole_day = info.then.all_day;
        sys_days day;
        if (info.then.all_day) {
            day = std::chrono::floor<days>(std::chrono::sys_seconds(std::chrono::seconds(info.then.start)));
            const std::chrono::year_month_day date(day);
            calendar->then = {static_cast<int>(date.year()), static_cast<int>(static_cast<unsigned>(date.month())),
                              static_cast<int>(static_cast<unsigned>(date.day())), 0, 0};
        } else {
            day = LocalDay_Of(Clock_ToLocal(static_cast<time_t>(info.then.start)));
            calendar->then = Local(info.then.start);
        }
        calendar->then_days = static_cast<int>((day - LocalDay_Of(Clock_ToLocal(info.now))).count());
        calendar->then_weekday = static_cast<int>(std::chrono::weekday(day).c_encoding());
    }
    calendar->days_ahead = CALENDAR_DAYS;
    calendar->age_minutes = info.age_minutes;
    calendar->late = info.late;
    calendar->connected = info.connected;
}

void ui_event_calendar_watch(bool watching) {
    Calendar_Watch(watching);
}
