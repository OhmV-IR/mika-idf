// Tests for the calendar: reading calendar files, which event is shown, and the service, with a pretend server and a
// pretend settings store. A minute is 10 ms here, see ASK_MINUTE_MS. See CMakeLists.txt for how to run them.
//
// The files in calendar_samples/ are made up. They have the form that Google Calendar and Outlook give theirs.
#include "CalendarDriver.h"
#include "CalendarLogic.h"
#include "CalendarReader.h"
#include "CalendarService.h"
#include "ClockService.h"
#include "Events.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "TimeZoneDriver.h"
#include "TimeZoneService.h"
#include "ui_events.h"  // The fake, without LVGL

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <variant>
#include <vector>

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

// UTC
static time_t At(int year_number, unsigned month_number, unsigned day_number, int hour = 0, int minute = 0) {
    const sys_days date = year(year_number) / month(month_number) / day(day_number);
    return static_cast<time_t>(seconds(date.time_since_epoch() + hours(hour) + minutes(minute)).count());
}

static struct tm Fields(time_t wall) {
    const auto day_of = floor<days>(sys_seconds(seconds(wall)));
    const year_month_day date(day_of);
    const auto rest = static_cast<int>(wall - seconds(day_of.time_since_epoch()).count());
    struct tm fields = {};
    fields.tm_year = static_cast<int>(date.year()) - 1900;
    fields.tm_mon = static_cast<int>(static_cast<unsigned>(date.month())) - 1;
    fields.tm_mday = static_cast<int>(static_cast<unsigned>(date.day()));
    fields.tm_hour = rest / 3600;
    fields.tm_min = rest / 60 % 60;
    fields.tm_sec = rest % 60;
    return fields;
}

// ---- The settings store, the clock and the tasks ----

static std::mutex s_fake_mutex;
static std::map<std::string, std::variant<int32_t, std::string>> s_stored;
static std::atomic<time_t> s_now = 0;  // 0: not known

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

bool Clock_Now(time_t* utc) {
    if (s_now == 0) {
        return false;
    }
    *utc = s_now;
    return true;
}
struct tm Clock_ToLocal(time_t utc) { return Fields(utc + TimeZone_SecondsAhead(TimeZone_Get().zone, utc)); }
void Clock_GiveZone(const std::function<time_t(time_t)>&) {}
bool TimeZoneDriver_Lookup(std::string*) { return false; }
void TimeZoneDriver_SetRule(const char*) {}

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}
bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    CHECK(priority == 1);  // It gives way to everything that makes sound
    return Service_StartTask(name, run, stack_bytes, priority);
}
void Service_LogMemory(const char*) {}

// ---- The server of the calendar ----

static const std::string LINK = "https://calendar.example.com/ical/private-0123/basic.ics";

static std::string s_calendar;  // What it gives
static CalendarAnswer s_answer = CALENDAR_ANSWER_ALL;
static std::vector<std::string> s_asked;   // Every link
static std::atomic<int> s_pieces = 0;
static std::function<void()> s_meanwhile;  // Happens while the next request is under way

CalendarAnswer CalendarDriver_Read(const std::string& link, const std::function<bool(std::string_view)>& take) {
    std::function<void()> meanwhile;
    std::string text;
    CalendarAnswer answer;
    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_asked.push_back(link);
        text = s_calendar;
        answer = s_answer;
        meanwhile.swap(s_meanwhile);
    }
    if (meanwhile) {
        meanwhile();
    }
    if (answer == CALENDAR_ANSWER_ALL) {
        for (size_t i = 0; i < text.size(); i += 100) {
            s_pieces++;
            if (!take(std::string_view(text).substr(i, 100))) {
                return CALENDAR_ANSWER_REFUSED;
            }
        }
    }
    return answer;
}

static void Answer(CalendarAnswer answer, const std::string& calendar = "") {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    s_answer = answer;
    s_calendar = calendar;
}

static int Asked() {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    return static_cast<int>(s_asked.size());
}

static bool Wait_Until(const std::function<bool()>& condition, milliseconds longest = 3000ms) {
    const auto until = steady_clock::now() + longest;
    while (!condition()) {
        if (steady_clock::now() > until) {
            return false;
        }
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

// Settings are written a moment later
static bool Is_Stored(const std::string& link) {
    return Wait_Until([&] {
        std::string stored = "(none)";
        SettingsStore_Read("calendar_link", &stored);
        return stored == link;
    }, 10000ms);
}

static void Wifi(WifiState state, const char* name = "Home") {
    Event event = {EVENT_WIFI, {}};
    event.wifi.state = state;
    snprintf(event.wifi.name, sizeof(event.wifi.name), "%s", state == WIFI_DISCONNECTED ? "" : name);
    Events_Publish(event);
}

// ---- Reading a file ----

namespace {
class Zones final : public CalendarZones {
    public:
        bool Knows(const std::string& zone) override { return TimeZone_Knows(zone); }
        int32_t SecondsAhead(const std::string& zone, time_t utc) override {
            return TimeZone_SecondsAhead(zone.empty() ? "America/New_York" : zone, utc);
        }
};
}  // namespace

// Ten past seven in the morning in New York, on a Wednesday. The clocks change on Sunday the 14th
static const time_t NOW = At(2027, 3, 10, 12, 10);

// The events that are read, in UTC and one to a line: "10 14:00-14:50 Lecture", or "12-13 Birthday" for a whole day
static std::string Events_In(std::string_view text, size_t piece = SIZE_MAX, time_t now = NOW) {
    Zones zones;
    CalendarReader reader(now, zones);
    bool good = true;
    for (size_t i = 0; good && i < text.size(); i += std::min(piece, text.size() - i)) {
        // In memory of exactly that size, so that a tool for memory errors notices a read beyond it
        const std::string_view part = text.substr(i, piece);
        const std::vector<char> exact(part.begin(), part.end());
        good = reader.Take({exact.data(), exact.size()});
    }
    PsramVector<CalendarEvent> events;
    if (!good || !reader.Finish(&events)) {
        return "(none)";
    }
    std::string lines;
    for (const CalendarEvent& event : events) {
        char line[200];
        const struct tm start = Fields(event.start);
        const struct tm end = Fields(event.end);
        if (event.all_day) {
            snprintf(line, sizeof(line), "%d-%d %s\n", start.tm_mday, end.tm_mday, event.name);
        } else {
            snprintf(line, sizeof(line), "%d %02d:%02d-%02d:%02d %s\n", start.tm_mday, start.tm_hour, start.tm_min,
                     end.tm_hour, end.tm_min, event.name);
        }
        lines += line;
    }
    return lines;
}

static std::string Calendar(const std::string& inside) {
    return "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n" + inside + "END:VCALENDAR\r\n";
}

static std::string One(const std::string& lines, const std::string& name = "X") {
    return "BEGIN:VEVENT\r\nUID:" + name + "@example.com\r\nSUMMARY:" + name + "\r\n" + lines + "END:VEVENT\r\n";
}

static std::string Sample(const char* name) {
    std::ifstream file(std::string(CALENDAR_SAMPLES) + "/" + name, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    CHECK(!text.str().empty());
    return text.str();
}

static void A_calendar_from_Google_is_read() {
    CHECK(Events_In(Sample("google.ics")) ==
          "10 14:00-14:50 Physics lecture\n"
          "11 01:30-03:00 Dinner with a very long name that is folded in the middle of \xC3\xA9, a letter of two bytes\n"
          "12-13 Sam\xE2\x80\x99s birthday\n"
          "15 13:00-13:50 Physics lecture\n"  // Still at 9 there, although the clocks changed
          "17 18:00-18:50 Physics lecture, moved\n"
          "22 00:00-01:00 Book club\n"
          "22 13:00-13:50 Physics lecture\n");
}

static void A_calendar_from_Outlook_is_read() {
    CHECK(Events_In(Sample("outlook.ics")) ==
          "12 04:00-04:30 Call from far away\n"
          "15-20 Reading break\n"
          "23 17:00-18:00 Project meeting\n");
}

// The internet cuts the file anywhere, and some servers end lines in the short way
static void Pieces_and_line_ends_make_no_difference() {
    for (const char* name : {"google.ics", "outlook.ics"}) {
        const std::string text = Sample(name);
        const std::string expected = Events_In(text);
        std::string plain;
        for (const char c : text) {
            if (c != '\r') {
                plain += c;
            }
        }
        CHECK(plain.size() < text.size());
        for (const size_t piece : {1, 2, 7, 64, 1000}) {
            CHECK(Events_In(text, piece) == expected);
            CHECK(Events_In(plain, piece) == expected);
        }
        CHECK(Events_In("\xEF\xBB\xBF" + text) == expected);
    }
}

static void Broken_calendars_do_no_harm() {
    CHECK(Events_In("") == "(none)" && Events_In("<!DOCTYPE html><html>") == "(none)" && Events_In("BEGIN:VCARD\r\n") == "(none)");
    CHECK(Events_In(Calendar("")).empty());
    for (const char* name : {"google.ics", "outlook.ics"}) {
        const std::string text = Sample(name);
        for (size_t length = 0; length + 20 < text.size(); length += 7) {
            CHECK(Events_In(text.substr(0, length)) == "(none)");  // Cut off, so it is not known what is missing
        }
        for (size_t i = 0; i < text.size(); i += 2) {
            for (const char letter : {'\n', ':', ';', '9', '-', '\0', '\xFF'}) {
                std::string changed = text;
                changed[i] = letter;
                Events_In(changed);
            }
        }
    }
    for (const char* wrong : {"DTSTART:2027031\r\n", "DTSTART:20271310T100000Z\r\n", "DTSTART:20270230T100000Z\r\n", "DTSTART:\r\n", ""}) {
        CHECK(Events_In(Calendar(One(wrong))).empty());
    }
    // The end is before the start
    CHECK(Events_In(Calendar(One("DTSTART:20270311T100000Z\r\nDTEND:20270311T090000Z\r\n"))) == "11 10:00-10:00 X\n");
    std::string deep;
    for (int i = 0; i < 1000; i++) {
        deep += "BEGIN:X\r\n";
    }
    CHECK(Events_In(Calendar(deep)) == "(none)");
    CHECK(Events_In("BEGIN:VCALENDAR\r\n" + deep.substr(0, 0) + "END:X\r\nEND:X\r\nEND:X\r\n").size() < 10);
}

static void Names_are_one_clean_line() {
    const auto name = [](const std::string& text) {
        const std::string line = Events_In(Calendar("BEGIN:VEVENT\r\nDTSTART:20270311T100000Z\r\nDTEND:20270311T110000Z\r\nSUMMARY:" + text +
                                                    "\r\nEND:VEVENT\r\n"));
        const std::string start = "11 10:00-11:00 ";
        return line.size() > start.size() ? line.substr(start.size(), line.size() - start.size() - 1) : line;
    };
    CHECK(name("A\\, B\\; C\\\\D: E") == "A, B; C\\D: E");
    CHECK(name("  Two\\nlines \\N and \t spaces ") == "Two lines and spaces");
    CHECK(name("") == "(No name)" && name(" \\n ") == "(No name)");
    CHECK(name("\xF0\x9F\x8E\x82 Party \xE2\x9D\xA4\xEF\xB8\x8F!") == "Party !");  // The fonts have no pictures
    CHECK(name("\xF0\x9F\x8E\x82") == "(No name)");
    CHECK(name("a\xFF" "b\xC3") == "ab");
    CHECK(name("Caf\xC3\xA9 \xE4\xBC\x9A\xE8\xAD\xB0") == "Caf\xC3\xA9 \xE4\xBC\x9A\xE8\xAD\xB0");
    std::string accents;
    for (int i = 0; i < 80; i++) {
        accents += "\xC3\xA9";
    }
    CHECK(name(accents).size() == 94);  // 95 bytes fit, but not half a letter
}

static void Times_are_read_in_their_zone() {
    const auto start = [](const std::string& line) { return Events_In(Calendar(One(line + "\r\nDURATION:PT1H\r\n"))); };
    CHECK(start("DTSTART:20270311T100000Z") == "11 10:00-11:00 X\n");
    CHECK(start("DTSTART;TZID=Europe/Paris:20270311T100000") == "11 09:00-10:00 X\n");
    CHECK(start("DTSTART;TZID=\"Europe/Paris\":20270311T100000") == "11 09:00-10:00 X\n");
    CHECK(start("DTSTART;VALUE=DATE-TIME;TZID=/example.org/2019/Europe/Paris:20270311T100000") == "11 09:00-10:00 X\n");
    CHECK(start("dtstart;tzid=Asia/Kolkata:20270311T100000") == "11 04:30-05:30 X\n");
    // Without a zone, or with one that nobody knows, it is the time of the device
    CHECK(start("DTSTART:20270311T100000") == "11 15:00-16:00 X\n");
    CHECK(start("DTSTART;TZID=Mars/Olympus:20270311T100000") == "11 15:00-16:00 X\n");
    CHECK(start("DTSTART;TZID=America/New_York:20270315T100000") == "15 14:00-15:00 X\n");

    // How long
    const auto lasts = [](const std::string& line) { return Events_In(Calendar(One("DTSTART:20270311T100000Z\r\n" + line))); };
    CHECK(lasts("") == "11 10:00-10:00 X\n");
    CHECK(lasts("DURATION:PT1H30M\r\n") == "11 10:00-11:30 X\n");
    CHECK(lasts("DURATION:P1DT2H\r\n") == "11 10:00-12:00 X\n");
    const auto days_of = [](const std::string& line) { return Events_In(Calendar(One("DTSTART;VALUE=DATE:20270311\r\n" + line))); };
    CHECK(days_of("") == "11-12 X\n");
    CHECK(days_of("DTEND;VALUE=DATE:20270311\r\n") == "11-12 X\n");
    CHECK(days_of("DTEND;VALUE=DATE:20270314\r\n") == "11-14 X\n");
    CHECK(days_of("DURATION:P2D\r\n") == "11-13 X\n");
}

static void Only_what_is_near_is_kept() {
    const auto at = [](const char* start, const char* end) {
        return Events_In(Calendar(One(std::string("DTSTART:") + start + "\r\nDTEND:" + end + "\r\n")));
    };
    CHECK(at("20270310T110000Z", "20270310T121000Z").empty());  // Just over
    CHECK(at("20270310T110000Z", "20270310T121100Z") == "10 11:00-12:11 X\n");
    CHECK(at("20260310T110000Z", "20280310T110000Z") == "10 11:00-11:00 X\n");
    CHECK(at("20270324T121000Z", "20270324T130000Z") == "24 12:10-13:00 X\n");
    CHECK(at("20270324T121100Z", "20270324T130000Z").empty());
}

static void Events_repeat() {
    // 9:00 in New York is 14:00 UTC until the 13th, and then 13:00
    const auto repeat = [](const std::string& start, const std::string& rule, const std::string& more = "") {
        const std::string all = Events_In(Calendar(One("DTSTART;TZID=America/New_York:" + start + "\r\nRRULE:" + rule + "\r\n" + more)));
        std::string days_only;  // Such as "10 11 12"
        size_t from = 0;
        while (from < all.size()) {
            days_only += (days_only.empty() ? "" : " ") + all.substr(from, all.find(' ', from) - from);
            from = all.find('\n', from) + 1;
        }
        return days_only;
    };
    CHECK(repeat("20270101T090000", "FREQ=DAILY") == "10 11 12 13 14 15 16 17 18 19 20 21 22 23");
    CHECK(repeat("20270101T090000", "FREQ=DAILY;INTERVAL=5") == "12 17 22");
    CHECK(repeat("20270309T090000", "FREQ=DAILY;COUNT=3") == "10 11");
    CHECK(repeat("20270101T090000", "FREQ=DAILY;COUNT=60").empty());
    CHECK(repeat("20270101T090000", "FREQ=DAILY;UNTIL=20270312T140000Z") == "10 11 12");
    CHECK(repeat("20270101T090000", "FREQ=DAILY;UNTIL=20270312T135959Z") == "10 11");
    CHECK(repeat("20270101T090000", "FREQ=DAILY;UNTIL=20270312") == "10 11 12");
    CHECK(repeat("20270101T090000", "FREQ=DAILY;BYMONTH=4").empty());
    CHECK(repeat("20270101T090000", "FREQ=WEEKLY") == "12 19");
    CHECK(repeat("20270104T090000", "FREQ=WEEKLY;BYDAY=TU,TH") == "11 16 18 23");
    CHECK(repeat("20270104T090000", "freq=weekly;byday=tu,th") == "11 16 18 23");
    CHECK(repeat("20270110T090000", "FREQ=MONTHLY").empty() == false);
    CHECK(repeat("20270131T090000", "FREQ=MONTHLY").empty());  // The 31st
    CHECK(repeat("20270101T090000", "FREQ=MONTHLY;BYMONTHDAY=12,-9") == "12 23");
    CHECK(repeat("20270101T090000", "FREQ=MONTHLY;BYDAY=2TH,-2TU,FR") == "11 12 19 23");
    CHECK(repeat("20270101T090000", "FREQ=MONTHLY;BYDAY=MO,TU,WE,TH,FR;BYSETPOS=10") == "12");
    CHECK(repeat("20200312T090000", "FREQ=YEARLY") == "12");
    CHECK(repeat("20200101T090000", "FREQ=YEARLY;BYMONTH=3;BYDAY=2SU") == "14");
    CHECK(repeat("20210312T090000", "FREQ=YEARLY;INTERVAL=4").empty());
    CHECK(repeat("20270101T090000", "FREQ=WEEKLY", "EXDATE;TZID=America/New_York:20270312T090000\r\n") == "19");
    CHECK(repeat("20270101T090000", "FREQ=WEEKLY", "EXDATE:20270312T140000Z,20270319T130000Z\r\n").empty());
    CHECK(repeat("20270101T090000", "FREQ=WEEKLY", "RDATE;TZID=America/New_York:20270312T090000,20270313T090000\r\n") == "12 13 19");
    // Not supported, or wrong: only the first time is known
    CHECK(repeat("20270311T090000", "FREQ=HOURLY") == "11" && repeat("20270311T090000", "FREQ=YEARLY;BYWEEKNO=11") == "11" &&
          repeat("20270311T090000", "FREQ=DAILY;INTERVAL=0") == "11" && repeat("20270311T090000", "x") == "11");
    CHECK(!Calendar_ParseRule("") && !Calendar_ParseRule("INTERVAL=2") && !Calendar_ParseRule("FREQ=WEEKLY;BYDAY=XX") &&
          Calendar_ParseRule("FREQ=WEEKLY;BYDAY=FR"));

    // Over the night when the clock changes, it ends at the same time as always
    CHECK(Events_In(Calendar(One("DTSTART;TZID=America/New_York:20270312T230000\r\nDTEND;TZID=America/New_York:20270313T070000\r\n"
                                 "RRULE:FREQ=DAILY;COUNT=3\r\n"))) ==
          "13 04:00-12:00 X\n14 04:00-11:00 X\n15 03:00-11:00 X\n");
    // Each year has a second Sunday, however long ago it began
    CHECK(Events_In(Calendar(One("DTSTART;VALUE=DATE:16010101\r\nRRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=2SU\r\n"))) == "14-15 X\n");
}

static void Single_times_are_changed_or_cancelled() {
    const std::string daily = One("DTSTART:20270311T100000Z\r\nDTEND:20270311T110000Z\r\nRRULE:FREQ=DAILY;COUNT=3\r\n");
    const std::string moved = One("RECURRENCE-ID:20270312T100000Z\r\nDTSTART:20270312T150000Z\r\nDTEND:20270312T160000Z\r\n");
    const std::string cancelled =
        One("RECURRENCE-ID:20270313T100000Z\r\nDTSTART:20270313T100000Z\r\nDTEND:20270313T110000Z\r\nSTATUS:CANCELLED\r\n");
    const std::string expected = "11 10:00-11:00 X\n12 15:00-16:00 X\n";
    CHECK(Events_In(Calendar(daily + moved + cancelled)) == expected);
    CHECK(Events_In(Calendar(cancelled + moved + daily)) == expected);  // In any order
    // By the time in another zone
    CHECK(Events_In(Calendar(daily + One("RECURRENCE-ID;TZID=Asia/Tokyo:20270312T190000\r\nDTSTART:20270320T100000Z\r\n"))) ==
          "11 10:00-11:00 X\n13 10:00-11:00 X\n20 10:00-10:00 X\n");
    // Of another event
    CHECK(Events_In(Calendar(daily + One("RECURRENCE-ID:20270312T100000Z\r\nSTATUS:CANCELLED\r\nDTSTART:20270312T100000Z\r\n", "Y"))) ==
          "11 10:00-11:00 X\n12 10:00-11:00 X\n13 10:00-11:00 X\n");
    // All of it is
    CHECK(Events_In(Calendar(One("DTSTART:20270311T100000Z\r\nRRULE:FREQ=DAILY\r\nSTATUS:CANCELLED\r\n"))).empty());
    // Moved from far away to here
    CHECK(Events_In(Calendar(One("DTSTART:20270401T100000Z\r\nRRULE:FREQ=DAILY\r\n") +
                             One("RECURRENCE-ID:20270420T100000Z\r\nDTSTART:20270311T100000Z\r\n"))) == "11 10:00-10:00 X\n");
}

// Twenty years of a full calendar, and one event with a picture in it. Memory does not grow with it
static void A_large_calendar_needs_little_memory() {
    const size_t before = g_psram_bytes;
    size_t most = 0, total = 0;
    PsramVector<CalendarEvent> events;
    {
        Zones zones;
        CalendarReader reader(NOW, zones);
        const auto take = [&](const std::string& text) {
            CHECK(reader.Take(text));
            total += text.size();
            most = std::max<size_t>(most, g_psram_bytes - before);
        };
        take("BEGIN:VCALENDAR\r\n");
        take("BEGIN:VEVENT\r\nDTSTART:20270311T100000Z\r\nSUMMARY:With a picture\r\nATTACH;ENCODING=BASE64:");
        for (int i = 0; i < 20000; i++) {
            take(std::string(74, 'A') + "\r\n ");
        }
        take("\r\nEND:VEVENT\r\n");
        const std::string notes(500, 'n');
        for (int i = 0; i < 20 * 366; i++) {
            const struct tm day = Fields(At(2010, 1, 1) + i * static_cast<time_t>(86400));
            char start[40];
            snprintf(start, sizeof(start), "DTSTART:%04d%02d%02d", day.tm_year + 1900, day.tm_mon + 1, day.tm_mday);
            for (int hour = 0; hour < 12; hour++) {
                char time[40];
                snprintf(time, sizeof(time), "T%02d0000Z\r\n", hour + 8);
                take(One(start + std::string(time) + "DESCRIPTION:" + notes + "\r\n", "Event " + std::to_string(i * 12 + hour)));
            }
        }
        for (int i = 0; i < 3000; i++) {  // And as many that repeat
            take(One("DTSTART:20200101T100000Z\r\nRRULE:FREQ=YEARLY;BYMONTH=6\r\n", "R" + std::to_string(i)));
        }
        take("END:VCALENDAR\r\n");
        CHECK(reader.Finish(&events));
    }
    printf("  %.1f MB were read with %.0f KB of memory\n", static_cast<double>(total) / 1e6, static_cast<double>(most) / 1024);
    CHECK(total > 40'000'000 && most < 110 * 1024);
    CHECK(events.size() == CALENDAR_MOST_EVENTS && events[0].start >= NOW);
    CHECK(events.back().start < At(2027, 3, 22));  // The soonest
    for (size_t i = 1; i < events.size(); i++) {
        CHECK(events[i - 1].start <= events[i].start);
    }
    PsramVector<CalendarEvent>().swap(events);
    CHECK(g_psram_bytes == before);
}

// Every limit is reached, with the longest lines and lists that there can be
static void The_strangest_calendar_needs_little_memory() {
    const size_t before = g_psram_bytes;
    size_t most = 0;
    Zones zones;
    CalendarReader reader(NOW, zones);
    const auto take = [&](const std::string& text) {
        reader.Take(text);
        most = std::max<size_t>(most, g_psram_bytes - before);
    };
    const std::string junk(40000, 'x');
    std::string dates;
    for (int i = 0; i < 2000; i++) {
        dates += "20270311T100000,";
    }
    take("BEGIN:VCALENDAR\r\n");
    for (int zone = 0; zone < 100; zone++) {
        take("BEGIN:VTIMEZONE\r\nTZID:Z" + std::to_string(zone) + junk + "\r\n");
        for (int i = 0; i < 100; i++) {
            take("BEGIN:STANDARD\r\nDTSTART:16010101T000000\r\nRRULE:FREQ=YEARLY;UNTIL=" + junk + "\r\nRDATE:" + dates +
                 "\r\nEND:STANDARD\r\n");
        }
        take("END:VTIMEZONE\r\n");
    }
    for (int i = 0; i < 2000; i++) {
        take("BEGIN:VEVENT\r\nUID:" + std::to_string(i) + "\r\nSUMMARY:" + junk + "\r\nDTSTART:20270311T100000Z\r\nRECURRENCE-ID:20270311T1000" +
             std::to_string(10 + i % 50) + "\r\nRRULE:" + junk + "\r\nRDATE:" + dates + "\r\nEXDATE:" + dates + "\r\nEND:VEVENT\r\n");
    }
    printf("  It took %.0f KB\n", static_cast<double>(most) / 1024);
    CHECK(most < 400 * 1024);
}

// ---- The link ----

static void Links_are_checked() {
    std::string link;
    CHECK(Calendar_CleanLink("  " + LINK + "\r\n", &link) == nullptr && link == LINK);
    CHECK(Calendar_HostOf(link) == "calendar.example.com");
    CHECK(Calendar_CleanLink("webcal://outlook.example.com/owa/calendar/a@b/reachcalendar.ics", &link) == nullptr);
    CHECK(link == "https://outlook.example.com/owa/calendar/a@b/reachcalendar.ics");
    CHECK(Calendar_CleanLink("HTTPS://example.com/a?b=c#part", &link) == nullptr && link == "https://example.com/a?b=c");
    CHECK(Calendar_HostOf("https://example.com?x") == "example.com" && Calendar_HostOf("") == "");
    CHECK(Calendar_CleanLink("https://example.com/" + std::string(980, 'a'), &link) == nullptr);
    CHECK(SETTING_CALENDAR_LINK.Set(link) && SETTING_CALENDAR_LINK.Get() == link);  // The longest fits
    SETTING_CALENDAR_LINK.Set("");
    link = "unchanged";
    for (const std::string& wrong :
         {std::string(""), std::string(" \n"), std::string("example.com/a.ics"), std::string("http://example.com/a.ics"),
          std::string("https://"), std::string("https://example.com"), std::string("https://example.com/"),
          std::string("https://example/a.ics"), std::string("https://user:password@example.com/a.ics"),
          std::string("https://example.com:80/a.ics"), std::string("https://exa mple.com/a.ics"),
          std::string("https://example.com/a\r\nHost: x"), std::string("https://example.com/\xC3\xA9"),
          std::string("https://example.com/calendar.html"), "https://example.com/" + std::string(1000, 'a')}) {
        const char* const problem = Calendar_CleanLink(wrong, &link);
        CHECK(problem != nullptr && link == "unchanged");
        CHECK(problem == nullptr || std::string(problem).find("example") == std::string::npos);
    }
}

// ---- What is shown ----

static ui_calendar_t Shown() {
    ui_calendar_t calendar;
    ui_event_calendar_now(&calendar);
    return calendar;
}

// At this time in New York
static ui_calendar_t Shown_At(int day, int hour, int minute = 0) {
    const time_t wall = At(2027, 3, day, hour, minute);
    s_now = wall + (day >= 14 ? 4 : 5) * 3600;
    return Shown();
}

static bool Is_At(const ui_date_time_t& time, int day, int hour, int minute) {
    return time.year == 2027 && time.month == 3 && time.day == day && time.hour == hour && time.minute == minute;
}

static std::string Timed(const char* name, const char* start, const char* end) {
    return One(std::string("DTSTART;TZID=America/New_York:202703") + start + "00\r\nDTEND;TZID=America/New_York:202703" + end + "00\r\n",
               name);
}

static std::string Whole_Days(const char* name, const char* start, const char* end) {
    return One(std::string("DTSTART;VALUE=DATE:202703") + start + "\r\nDTEND;VALUE=DATE:202703" + end + "\r\n", name);
}

static void Read_This(const std::string& events) {
    Answer(CALENDAR_ANSWER_ALL, Calendar(events));
    Shown_At(10, 7);
    CHECK(Calendar_SetLink(LINK) == nullptr);
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_READY; }));
}

static void The_next_event_is_shown_until_it_ends() {
    Read_This(Timed("Breakfast", "10T0800", "10T0830") + Timed("Lecture", "10T0930", "10T1045") +
              Timed("Lab", "10T1030", "10T1200") + Timed("Early", "11T0830", "11T0900"));
    ui_calendar_t shown = Shown_At(10, 7, 0);
    CHECK(shown.show == UI_EVENT_NEXT && strcmp(shown.name, "Breakfast") == 0 && shown.minutes == 60 && !shown.has_then);
    CHECK(Is_At(shown.start, 10, 8, 0) && Is_At(shown.end, 10, 8, 30) && shown.connected && !shown.late && !shown.hour_24);
    shown = Shown_At(10, 8);
    CHECK(shown.show == UI_EVENT_NOW && strcmp(shown.name, "Breakfast") == 0 && shown.minutes == 30);
    CHECK(shown.has_then && strcmp(shown.then_name, "Lecture") == 0 && Is_At(shown.then, 10, 9, 30) && shown.then_days == 0);
    shown = Shown_At(10, 8, 30);
    CHECK(shown.show == UI_EVENT_NEXT && strcmp(shown.name, "Lecture") == 0 && shown.minutes == 60);
    s_now = s_now + 3599;  // The last second is still a minute
    CHECK(Shown().show == UI_EVENT_NEXT && Shown().minutes == 1);
    // Two at the same time: the one that began last
    shown = Shown_At(10, 10, 40);
    CHECK(shown.show == UI_EVENT_NOW && strcmp(shown.name, "Lab") == 0 && !shown.has_then);
    // Nothing is left
    shown = Shown_At(10, 12);
    CHECK(shown.show == UI_EVENT_NOTHING_TODAY && shown.name[0] == '\0' && shown.has_then && shown.days_ahead == 14);
    CHECK(strcmp(shown.then_name, "Early") == 0 && shown.then_days == 1 && shown.then_weekday == 4 && !shown.then_whole_day);
    CHECK(Is_At(shown.then, 11, 8, 30));
    shown = Shown_At(11, 9);
    CHECK(shown.show == UI_EVENT_NOTHING_TODAY && !shown.has_then);
    SETTING_HOUR_24.Set(true);
    CHECK(Shown().hour_24);
    SETTING_HOUR_24.Set(false);
}

static void Whole_days_give_way_to_times() {
    Read_This(Whole_Days("Holidays", "08", "13") + Whole_Days("Birthday", "10", "11") + Timed("Dinner", "10T1900", "10T2100") +
              Timed("Trip", "11T1200", "13T1200") + Whole_Days("Fair", "16", "17") + Timed("Call", "16T2300", "17T0100"));
    ui_calendar_t shown = Shown_At(10, 9);
    CHECK(shown.show == UI_EVENT_NEXT && strcmp(shown.name, "Dinner") == 0);
    shown = Shown_At(10, 21);
    CHECK(shown.show == UI_EVENT_WHOLE_DAY && strcmp(shown.name, "Birthday") == 0 && shown.more_whole_days == 1);  // The shortest
    shown = Shown_At(10, 23, 59);
    CHECK(shown.show == UI_EVENT_WHOLE_DAY);
    shown = Shown_At(11, 0);
    CHECK(shown.show == UI_EVENT_NEXT && strcmp(shown.name, "Trip") == 0);
    // Once it has begun, one of days is like one for whole days
    shown = Shown_At(12, 10);
    CHECK(shown.show == UI_EVENT_WHOLE_DAY && strcmp(shown.name, "Trip") == 0 && shown.more_whole_days == 1);
    shown = Shown_At(13, 11, 59);
    CHECK(shown.show == UI_EVENT_WHOLE_DAY && strcmp(shown.name, "Trip") == 0 && shown.more_whole_days == 0);
    // On a day that is still to come, one with a time comes first too
    shown = Shown_At(13, 12);
    CHECK(shown.show == UI_EVENT_NOTHING_TODAY && strcmp(shown.then_name, "Call") == 0 && shown.then_days == 3 &&
          shown.then_weekday == 2);
    // Past midnight it goes on
    shown = Shown_At(17, 0, 30);
    CHECK(shown.show == UI_EVENT_NOW && strcmp(shown.name, "Call") == 0 && shown.minutes == 30);

    Read_This(Whole_Days("Fair", "16", "17"));
    shown = Shown_At(10, 9);
    CHECK(shown.show == UI_EVENT_NOTHING_TODAY && shown.then_whole_day && shown.then_days == 6 && Is_At(shown.then, 16, 0, 0));
}

// ---- The service ----

static void It_is_quiet_without_a_link_or_internet() {
    s_now = NOW;
    CHECK(Shown().state == UI_CALENDAR_NOT_SET_UP && Calendar_Host().empty());
    CHECK(Calendar_Start());
    Wifi(WIFI_CONNECTED);
    std::this_thread::sleep_for(50ms);
    CHECK(Asked() == 0);
    Wifi(WIFI_DISCONNECTED);
    CHECK(Calendar_SetLink("http://example.com/a.ics") != nullptr && Shown().state == UI_CALENDAR_NOT_SET_UP);
    CHECK(Calendar_SetLink(LINK + "\n") == nullptr);
    CHECK(Shown().state == UI_CALENDAR_NO_WIFI && Calendar_Host() == "calendar.example.com");
    Wifi(WIFI_CONNECTING);
    CHECK(Shown().state == UI_CALENDAR_LOADING);
    s_now = 0;  // Joined, but the time is not known yet
    Wifi(WIFI_CONNECTED);
    std::this_thread::sleep_for(50ms);
    CHECK(Asked() == 0 && Shown().state == UI_CALENDAR_LOADING);
    Answer(CALENDAR_ANSWER_ALL, Sample("google.ics"));
    s_now = NOW;
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_READY; }));
    CHECK(strcmp(Shown().name, "Physics lecture") == 0 && s_asked[0] == LINK);
    CHECK(Is_Stored(LINK));
}

static void It_is_read_again_every_half_hour() {
    const int before = Asked();
    const auto start = steady_clock::now();
    CHECK(Wait_Until([before] { return Asked() >= before + 4; }));
    CHECK(steady_clock::now() - start > 850ms);  // Three times 300 ms and a part. No upper limit, a busy PC is slow
    Answer(CALENDAR_ANSWER_ALL, Sample("outlook.ics"));
    CHECK(Wait_Until([] { return Shown().show == UI_EVENT_NOTHING_TODAY; }));
    CHECK(strcmp(Shown().then_name, "Call from far away") == 0);
}

static void Without_an_answer_the_events_get_old() {
    // Only half of it came
    Answer(CALENDAR_ANSWER_ALL, Sample("google.ics").substr(0, 2000));
    const int before = Asked();
    CHECK(Wait_Until([before] { return Asked() >= before + 3; }));
    CHECK(Shown().state == UI_CALENDAR_READY && strcmp(Shown().then_name, "Call from far away") == 0);
    Answer(CALENDAR_ANSWER_NONE);
    CHECK(Wait_Until([] { return Shown().late; }) && Shown().age_minutes >= 45 && Shown().connected);
    // After a day, which is 14.4 s here
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_NO_ANSWER; }, 20000ms));
    // Looking at it asks at once, and then every minute
    Calendar_Watch(true);
    const int watched = Asked();
    CHECK(Wait_Until([watched] { return Asked() >= watched + 5; }, 250ms));
    Answer(CALENDAR_ANSWER_ALL, Sample("google.ics"));
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_READY; }));
    Calendar_Watch(false);
}

static void A_link_that_stops_working_takes_the_events_along() {
    Answer(CALENDAR_ANSWER_REFUSED);
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_BAD_LINK; }));
    CHECK(Shown().name[0] == '\0' && Shown().then_name[0] == '\0');
    Answer(CALENDAR_ANSWER_ALL, "<html>Sign in</html>");
    const int before = Asked();
    CHECK(Wait_Until([before] { return Asked() >= before + 2; }));
    CHECK(Shown().state == UI_CALENDAR_BAD_LINK);
    // It is tried again, because a server can be wrong about it
    Answer(CALENDAR_ANSWER_ALL, Sample("google.ics"));
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_READY; }));
}

static void What_an_old_link_gave_is_not_shown() {
    const std::string other = "https://calendar.example.com/other.ics";
    // The user puts another link there while the first is being read
    std::atomic<bool> changed = false;
    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_meanwhile = [&] {
            Answer(CALENDAR_ANSWER_NONE);
            CHECK(Calendar_SetLink(other) == nullptr);
            changed = true;
        };
    }
    CHECK(Wait_Until([&] { return changed.load(); }));
    CHECK(Wait_Until([&] {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        return s_asked.back() == other;
    }));
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_NO_ANSWER; }));
    Answer(CALENDAR_ANSWER_ALL, Sample("google.ics"));
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_READY; }));
    // And removes it
    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_meanwhile = [&] { Calendar_RemoveLink(); };
    }
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_NOT_SET_UP; }));
    const int asked = Asked();
    std::this_thread::sleep_for(400ms);
    CHECK(Asked() == asked && Shown().state == UI_CALENDAR_NOT_SET_UP && Calendar_Host().empty());
    CHECK(Is_Stored(""));
}

// The user corrects the date by hand, or flies away. Without a zone in the calendar, a time is that of the device
static void Another_time_or_zone_reads_it_again() {
    Answer(CALENDAR_ANSWER_ALL, Calendar(One("DTSTART:20270311T100000\r\nDURATION:PT1H\r\n", "Tea")));
    s_now = NOW - 60 * 86400;
    CHECK(Calendar_SetLink(LINK) == nullptr);
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_READY; }));
    CHECK(Shown().show == UI_EVENT_NOTHING_TODAY && !Shown().has_then);
    const auto start = steady_clock::now();
    s_now = NOW;
    CHECK(Wait_Until([] { return Shown().has_then; }) && Shown().then.hour == 10);
    CHECK(TimeZone_Set("Europe/Paris"));
    CHECK(Shown().then.hour == 16);
    CHECK(Wait_Until([] { return Shown().then.hour == 10; }));
    CHECK(steady_clock::now() - start < 250ms);  // Not only when it is due, 300 ms after it was read
    CHECK(TimeZone_Set("America/New_York"));
    const int asked = Asked();
    CHECK(Wait_Until([asked] { return Asked() > asked; }));
    std::this_thread::sleep_for(100ms);
    CHECK(Asked() == asked + 1);  // Once is enough
}

static void Another_link_does_not_wait_for_the_rest_of_the_first() {
    Answer(CALENDAR_ANSWER_ALL, Sample("google.ics"));
    s_pieces = 0;
    {
        std::lock_guard<std::mutex> lock(s_fake_mutex);
        s_meanwhile = [] { Calendar_RemoveLink(); };
    }
    CHECK(Wait_Until([] { return s_pieces > 0; }));
    std::this_thread::sleep_for(20ms);
    CHECK(s_pieces == 1 && Shown().state == UI_CALENDAR_NOT_SET_UP);
}

static void Too_little_memory_is_no_disaster() {
    Answer(CALENDAR_ANSWER_ALL, Sample("google.ics"));
    g_psram_limit = g_psram_bytes + 200;
    CHECK(Calendar_SetLink(LINK) == nullptr);
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_NO_ANSWER; }));
    g_psram_limit = SIZE_MAX;
    Calendar_Watch(true);
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_READY; }));
    Calendar_Watch(false);
}

static void After_a_restart_the_link_is_there() {
    s_stored["calendar_link"] = LINK;
    s_now = NOW;
    CHECK(Settings_Start() && TimeZone_Set("America/New_York"));
    Answer(CALENDAR_ANSWER_ALL, Sample("google.ics"));
    CHECK(Shown().state == UI_CALENDAR_NO_WIFI);
    CHECK(Calendar_Start());
    Wifi(WIFI_CONNECTED);
    CHECK(Wait_Until([] { return Shown().state == UI_CALENDAR_READY; }));
}

int main(int argc, char** argv) {
    g_started = true;
    const std::string part = argc > 1 ? argv[1] : "";
#define RUN(test) (printf("%s\n", #test), test())
    if (part == "restart") {
        After_a_restart_the_link_is_there();
    } else if (part == "reading") {
        RUN(A_calendar_from_Google_is_read);
        RUN(A_calendar_from_Outlook_is_read);
        RUN(Pieces_and_line_ends_make_no_difference);
        RUN(Broken_calendars_do_no_harm);
        RUN(Names_are_one_clean_line);
        RUN(Times_are_read_in_their_zone);
        RUN(Only_what_is_near_is_kept);
        RUN(Events_repeat);
        RUN(Single_times_are_changed_or_cancelled);
        RUN(A_large_calendar_needs_little_memory);
        RUN(The_strangest_calendar_needs_little_memory);
    } else {
        CHECK(Settings_Start());
        CHECK(TimeZone_Set("America/New_York"));
        RUN(Links_are_checked);
        RUN(It_is_quiet_without_a_link_or_internet);
        RUN(It_is_read_again_every_half_hour);
        RUN(Without_an_answer_the_events_get_old);
        RUN(A_link_that_stops_working_takes_the_events_along);
        RUN(What_an_old_link_gave_is_not_shown);
        RUN(Another_time_or_zone_reads_it_again);
        RUN(Another_link_does_not_wait_for_the_rest_of_the_first);
        RUN(Too_little_memory_is_no_disaster);
        RUN(The_next_event_is_shown_until_it_ends);
        RUN(Whole_days_give_way_to_times);
    }
    printf(s_failures == 0 ? "All calendar tests passed\n" : "%d calendar checks failed\n", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The service's thread still runs
}
