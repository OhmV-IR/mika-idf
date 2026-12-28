#include "CalendarService.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <new>

#include "AskSchedule.h"
#include "CalendarDriver.h"
#include "CalendarLogic.h"
#include "CalendarReader.h"
#include "ClockService.h"
#include "Events.h"
#include "Services.h"
#include "Settings.h"
#include "TimeZoneService.h"

using std::chrono::steady_clock;

// How old the events can be until they are late, and until they are no longer shown
static constexpr AskMinutes LATE_AFTER{45};
static constexpr AskMinutes FORGET_AFTER{24 * 60};

// If the clock jumps by more, such as when the date is corrected by hand, other events are the next ones
static constexpr int64_t JUMP = 60 * 60;

// The task looks this often if there is internet, as that of the weather does
static constexpr std::chrono::milliseconds LOOK_EVERY(ASK_MINUTE_MS / 20);

// Held while using anything below. Never held while reading the calendar, so the UI task never waits for that
static std::mutex s_mutex;
static std::condition_variable s_wake;
static bool s_woken = false;
static AskSchedule s_schedule;
static bool s_watched = false;
static std::atomic<uint32_t> s_link_number = 0;  // A new one whenever the link changes. What another one gave is not used

static bool s_read = false;  // The events are those of the calendar
static steady_clock::time_point s_read_at;
static time_t s_read_utc = 0;     // The clock and the zone then. What was kept depends on both
static std::string s_read_zone;
static PsramVector<CalendarEvent> s_events;
static bool s_bad_link = false;

static bool Wifi_Now(WifiStatus* wifi) {
    Event event;
    if (!Events_Latest(EVENT_WIFI, &event)) {
        return false;
    }
    *wifi = event.wifi;
    return true;
}

// ---- What others ask ----

CalendarInfo Calendar_Get() {
    CalendarInfo info = {};
    WifiStatus wifi = {};
    const bool known = Wifi_Now(&wifi);
    info.connected = known && wifi.state == WIFI_CONNECTED;
    if (SETTING_CALENDAR_LINK.Get().empty()) {
        info.state = CALENDAR_NOT_SET_UP;
        return info;
    }
    time_t utc = 0;
    const bool has_time = Clock_Now(&utc);
    const auto now = steady_clock::now();
    std::lock_guard<std::mutex> lock(s_mutex);
    const auto age = now - s_read_at;
    if (s_read && has_time && age < FORGET_AFTER) {
        info.state = CALENDAR_READY;
        info.age_minutes = static_cast<uint32_t>(std::chrono::floor<AskMinutes>(age).count());
        info.late = age >= LATE_AFTER;
        Calendar_Choose(s_events, utc, Clock_ToLocal, &info);
    } else if (s_bad_link) {
        info.state = CALENDAR_BAD_LINK;
    } else if (!info.connected) {
        // While it joins a network, it may soon be there
        info.state = known && wifi.state == WIFI_CONNECTING ? CALENDAR_LOADING : CALENDAR_NO_WIFI;
    } else {
        info.state = s_schedule.Failed() ? CALENDAR_NO_ANSWER : CALENDAR_LOADING;
    }
    return info;
}

// With the lock held
static void Ask_Now() {
    s_schedule.AskNow(steady_clock::now());
    s_woken = true;
    s_wake.notify_all();
}

void Calendar_Watch(bool watching) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_watched = watching;
    if (watching && s_schedule.Failed()) {
        Ask_Now();
    }
}

static void Set_Link(const std::string& link) {
    SETTING_CALENDAR_LINK.Set(link);
    std::lock_guard<std::mutex> lock(s_mutex);
    s_link_number++;
    s_read = false;
    s_bad_link = false;
    PsramVector<CalendarEvent>().swap(s_events);
    s_schedule = {};
    Ask_Now();
}

const char* Calendar_SetLink(std::string_view typed) {
    std::string link;
    const char* const problem = Calendar_CleanLink(typed, &link);
    if (problem == nullptr) {
        Set_Link(link);  // Also the same one again, which reads it at once
    }
    return problem;
}

void Calendar_RemoveLink() {
    Set_Link("");
}

std::string Calendar_Host() {
    return Calendar_HostOf(SETTING_CALENDAR_LINK.Get());
}

// ---- The task ----

namespace {
class Zones final : public CalendarZones {
    public:
        bool Knows(const std::string& zone) override { return TimeZone_Knows(zone); }
        int32_t SecondsAhead(const std::string& zone, time_t utc) override {
            return TimeZone_SecondsAhead(zone.empty() ? here : zone, utc);
        }

    private:
        const std::string here = TimeZone_Get().zone;
};
}  // namespace

// `number` is that of the link. Once there is another one, the rest is not waited for
static CalendarAnswer Read_Calendar(const std::string& link, uint32_t number, time_t now, PsramVector<CalendarEvent>* events) {
    Zones zones;
    CalendarReader reader(now, zones);
    bool full = false;
    const CalendarAnswer answer = CalendarDriver_Read(link, [&](std::string_view piece) {
        if (number != s_link_number) {
            return false;
        }
        try {
            return reader.Take(piece);
        } catch (const std::bad_alloc&) {
            full = true;  // Not out of here, or the connection would stay open
            return false;
        }
    });
    if (full) {
        throw std::bad_alloc();
    }
    if (answer != CALENDAR_ANSWER_ALL) {
        return answer;
    }
    if (reader.NotSupported() > 0) {
        printf("Calendar: %u events repeat in a way that is not supported\n", static_cast<unsigned>(reader.NotSupported()));
    }
    if (reader.Finish(events)) {
        return CALENDAR_ANSWER_ALL;
    }
    return reader.NoCalendar() ? CALENDAR_ANSWER_REFUSED : CALENDAR_ANSWER_NONE;  // Or it is not complete
}

// With the lock held
static bool Is_Time_Changed(time_t now, const std::string& zone) {
    const auto passed = std::chrono::duration_cast<std::chrono::seconds>(steady_clock::now() - s_read_at).count();
    return s_read && (std::abs(static_cast<int64_t>(now) - s_read_utc - passed) > JUMP || zone != s_read_zone);
}

static void Ask() {
    static std::string s_joined;  // The network, or empty without internet. Only for this task
    WifiStatus wifi = {};
    if (!Wifi_Now(&wifi) || wifi.state != WIFI_CONNECTED) {
        s_joined.clear();
        return;  // Quiet without internet
    }
    const std::string link = SETTING_CALENDAR_LINK.Get();
    time_t now = 0;
    if (link.empty() || !Clock_Now(&now)) {
        return;  // Without the time, nobody knows which event is next. It comes soon after connecting
    }
    const std::string zone = TimeZone_Get().zone;
    uint32_t number = 0;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_joined != wifi.name) {
            s_joined = wifi.name;
            if (s_schedule.Failed()) {
                s_schedule.AskNow(steady_clock::now());
            }
        }
        if (Is_Time_Changed(now, zone) && !s_schedule.Failed()) {
            s_schedule.AskNow(steady_clock::now());
        }
        if (steady_clock::now() < s_schedule.Due()) {
            return;
        }
        number = s_link_number;
    }
    if (link != SETTING_CALENDAR_LINK.Get()) {
        return;  // It changed in between. The new one is read at the next look
    }
    const auto started = steady_clock::now();
    PsramVector<CalendarEvent> events;
    const CalendarAnswer answer = Read_Calendar(link, number, now, &events);
    if (answer == CALENDAR_ANSWER_NONE && (!Wifi_Now(&wifi) || wifi.state != WIFI_CONNECTED)) {
        return;  // The connection was lost meanwhile. It is asked as soon as it is back
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    if (number != s_link_number) {
        return;
    }
    s_schedule.Finished(answer == CALENDAR_ANSWER_ALL, s_watched, steady_clock::now());
    s_bad_link = answer == CALENDAR_ANSWER_REFUSED;
    if (answer == CALENDAR_ANSWER_ALL) {
        s_read = true;
        s_read_at = steady_clock::now();
        s_read_utc = now + std::chrono::duration_cast<std::chrono::seconds>(s_read_at - started).count();
        s_read_zone = zone;
        s_events.swap(events);
        printf("Calendar: read, %u events in the next days\n", static_cast<unsigned>(s_events.size()));
    } else if (s_bad_link) {
        s_read = false;  // Such as after the user reset the link, so that nobody sees the events any more
        s_events.clear();
        printf("Calendar: the link does not work\n");
    } else {
        printf("Calendar: no answer, keeping the last one\n");
    }
}

static void Calendar_Run() {
    bool logged = false;
    while (true) {
        try {
            Ask();
            if (!logged && Calendar_Get().state == CALENDAR_READY) {
                logged = true;
                Service_LogMemory("after reading the calendar");
            }
        } catch (const std::bad_alloc&) {
            printf("Calendar: too little memory\n");
            std::lock_guard<std::mutex> lock(s_mutex);
            s_schedule.Finished(false, false, steady_clock::now());
        }
        std::unique_lock<std::mutex> lock(s_mutex);
        s_wake.wait_for(lock, LOOK_EVERY, [] { return s_woken; });
        s_woken = false;
    }
}

bool Calendar_Start() {
    // The lowest priority, because the encryption and a long calendar keep the processor busy, and nothing is in a hurry
    return Service_StartTaskInPsram("Calendar", Calendar_Run, 8192, 1);
}
