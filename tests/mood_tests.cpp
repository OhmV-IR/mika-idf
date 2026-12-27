// Tests for when the device asks for a mood and for keeping the answers: the rules, and the service with a pretend clock and storage. See
// CMakeLists.txt for how to run them. With the argument "keep" moods are chosen, with "restart" the device asked today
// and restarted since, and with "unreadable" the saved file cannot be read. What the UI task does with it is in ui_task_tests.cpp.
#include "ClockService.h"
#include "Events.h"
#include "Messages.h"
#include "MoodLog.h"
#include "MoodService.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "Storage.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono;
using namespace std::chrono_literals;

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

static sys_days Date(int year_number, unsigned month_number, unsigned day_number) {
    return year(year_number) / month(month_number) / day(day_number);
}

// ---- The clock, the storage and the settings ----

static std::mutex s_mutex;
static time_t s_local = 0;  // What the local clock shows, as if it were UTC. 0: the time cannot be trusted
static std::string s_file;
static StorageLoadResult s_load = STORAGE_NO_FILE;
static bool s_load_waits = false;
static bool s_save_fails = false;
static int s_saves = 0;
static std::vector<std::string> s_messages;

bool Clock_Now(time_t* utc) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_local != 0) {
        *utc = s_local;
    }
    return s_local != 0;
}

struct tm Clock_ToLocal(time_t utc) {
    const sys_seconds time{seconds(utc)};
    const sys_days date = floor<days>(time);
    const year_month_day ymd(date);
    const hh_mm_ss<seconds> clock(time - date);
    struct tm result = {};
    result.tm_year = (int)ymd.year() - 1900;
    result.tm_mon = (int)(unsigned)ymd.month() - 1;
    result.tm_mday = (int)(unsigned)ymd.day();
    result.tm_hour = (int)clock.hours().count();
    result.tm_min = (int)clock.minutes().count();
    result.tm_sec = (int)clock.seconds().count();
    return result;
}

static void Set_Time(sys_days date, int hour, int minute = 0, int second = 0) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_local = (time_t)(seconds(date.time_since_epoch()) + hours(hour) + minutes(minute) + seconds(second)).count();
}

bool Service_StartTask(const char*, void (*run)(), uint32_t stack_bytes, unsigned) {
    CHECK(stack_bytes >= 8192);  // What Storage needs
    std::thread(run).detach();
    return true;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

StorageLoadResult Storage_Load(const char* name, std::string* contents) {
    CHECK(strcmp(name, "mood.txt") == 0);
    while (true) {
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            if (!s_load_waits) {
                if (s_load == STORAGE_LOADED) {
                    *contents = s_file;
                }
                return s_load;
            }
        }
        std::this_thread::sleep_for(1ms);
    }
}

bool Storage_Save(const char* name, const std::string& contents) {
    std::lock_guard<std::mutex> lock(s_mutex);
    CHECK(strcmp(name, "mood.txt") == 0);
    s_saves++;
    if (!s_save_fails) {
        s_file = contents;
    }
    return !s_save_fails;
}

void Message_Show(const char* title, const char*, const char*) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_messages.push_back(title);
}

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char*, int32_t*) { return false; }
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }

// ---- The rules ----

static MoodLog::Now At(sys_days day, int hour) { return {day, hour}; }

static const sys_days TODAY = Date(2026, 12, 31);
static const sys_days TOMORROW = Date(2027, 1, 1);

static void It_asks_once_a_day_from_18_00() {
    MoodLog log;
    for (const int hour : {0, 9, 17}) {
        CHECK(!log.Ask(At(TODAY, hour), false));
    }
    CHECK(log.Ask(At(TODAY, 18), false));
    for (const int hour : {18, 19, 23}) {
        CHECK(!log.Ask(At(TODAY, hour), false));
    }
    CHECK(!log.Ask(At(TOMORROW, 0), false) && !log.Ask(At(TOMORROW, 17), false));
    CHECK(log.Ask(At(TOMORROW, 23), false) && !log.Ask(At(TOMORROW, 23), false));  // However late the first wake is
}

static void Busy_or_without_the_time_it_asks_at_a_later_wake() {
    MoodLog log;
    CHECK(!log.Ask(At(TODAY, 18), true) && !log.Ask(At(TODAY, 19), true));
    CHECK(log.Ask(At(TODAY, 20), false));

    MoodLog other;
    CHECK(!other.Ask(std::nullopt, false) && !other.Skip(std::nullopt));
    CHECK(other.Format() == "mood 1\n");
    CHECK(other.Ask(At(TODAY, 20), false));
}

static void Skipping_is_for_the_day_of_the_question() {
    const sys_days later = TOMORROW + days(1);
    MoodLog log;
    CHECK(log.Ask(At(TODAY, 23), false));
    CHECK(!log.Skip(At(TODAY, 23)));  // It counts as asked already, so nothing is new
    CHECK(!log.Ask(At(TODAY, 23), false));

    // After midnight, and the next evening it asks again
    CHECK(!log.Skip(At(TOMORROW, 0)) && !log.Skip(At(TOMORROW, 17)));
    CHECK(log.Ask(At(TOMORROW, 18), false));

    // Left open until the next evening, when a wake makes it the question of that day
    CHECK(log.Ask(At(later, 19), false) && !log.Skip(At(later, 20)));
    CHECK(!log.Ask(At(later, 21), false) && log.Ask(At(later + days(1), 18), false));
}

static void Skipping_with_another_clock_than_when_it_asked() {
    // Unknown by now: the day of the question still counts
    MoodLog log;
    CHECK(log.Ask(At(TODAY, 20), false) && !log.Skip(std::nullopt));
    CHECK(!log.Ask(At(TODAY, 21), false) && log.Ask(At(TOMORROW, 18), false));

    // It was years ahead, and is put right while the question is open: the user meant today
    MoodLog ahead;
    CHECK(ahead.Ask(At(Date(2030, 6, 1), 20), false));
    CHECK(ahead.Skip(At(TODAY, 17)) && !ahead.Skip(At(TODAY, 17)));
    CHECK(!ahead.Ask(At(TODAY, 18), false) && ahead.Ask(At(TOMORROW, 18), false));

    // It was behind: that looks the same as a question that was left open, so it rather asks once more
    MoodLog behind;
    CHECK(behind.Ask(At(Date(2020, 1, 1), 20), false) && !behind.Skip(At(TODAY, 17)));
    CHECK(behind.Ask(At(TODAY, 18), false));

    // Nothing was ever asked
    MoodLog fresh;
    CHECK(fresh.Skip(At(TODAY, 10)) && !fresh.Ask(At(TODAY, 18), false) && fresh.Ask(At(TOMORROW, 18), false));
}

static void A_clock_that_jumps_neither_repeats_nor_silences_it() {
    // Within the day, back and forth over 18:00
    MoodLog log;
    CHECK(log.Ask(At(TODAY, 18), false));
    CHECK(!log.Ask(At(TODAY, 12), false) && !log.Ask(At(TODAY, 21), false));

    // Ahead over 18:00
    CHECK(!log.Ask(At(TOMORROW, 3), false) && log.Ask(At(TOMORROW, 19), false));

    // It was years ahead, and is put right
    CHECK(log.Ask(At(Date(2030, 6, 1), 20), false));
    CHECK(!log.Ask(At(TOMORROW, 9), false));
    CHECK(log.Ask(At(TOMORROW, 18), false) && !log.Ask(At(TOMORROW, 19), false));
}

static void The_log_is_saved_and_loaded() {
    MoodLog log;
    log.Ask(At(TODAY, 18), false);
    CHECK(log.Format() == "mood 1\nasked 2026-12-31\n");
    MoodLog loaded;
    CHECK(loaded.Parse(log.Format()) && loaded.Format() == log.Format());
    CHECK(!loaded.Ask(At(TODAY, 19), false));

    CHECK(!loaded.Parse("") && !loaded.Parse("mood 2\nasked 2026-01-01\n") && !loaded.Parse("\x01garbage"));
    CHECK(loaded.Format() == log.Format());  // Left as it was
    CHECK(loaded.Parse("mood 1\nasked 2026-02-30\nmore\n\n") && loaded.Format() == "mood 1\n");
}

static void A_day_has_one_mood_and_only_the_last_counts() {
    MoodLog log;
    CHECK(!log.Of(TODAY) && log.Days().empty());
    CHECK(log.Choose(TODAY, MOOD_SAD) && log.Of(TODAY) == MOOD_SAD);
    CHECK(!log.Choose(TODAY, MOOD_SAD));  // Nothing new
    CHECK(log.Choose(TODAY, MOOD_HAPPY) && log.Of(TODAY) == MOOD_HAPPY && log.Days().size() == 1);
    CHECK(!log.Of(TOMORROW));
    CHECK(log.Choose(TOMORROW, MOOD_NEUTRAL) && log.Of(TODAY) == MOOD_HAPPY && log.Of(TOMORROW) == MOOD_NEUTRAL);

    // The clock was put back: in between, and before all others
    const sys_days before = TODAY - days(5);
    CHECK(log.Choose(before, MOOD_SAD) && log.Choose(before + days(1), MOOD_NEUTRAL));
    CHECK(log.Days().size() == 4);
    for (size_t i = 1; i < log.Days().size(); i++) {
        CHECK(log.Days()[i - 1].day < log.Days()[i].day);
    }
    CHECK(log.Of(before) == MOOD_SAD && log.Of(before + days(1)) == MOOD_NEUTRAL && log.Of(TODAY) == MOOD_HAPPY);

    CHECK(log.Clear() && !log.Clear() && log.Days().empty() && !log.Of(TODAY));
}

static void It_does_not_ask_on_a_day_that_has_a_mood() {
    MoodLog log;
    log.Choose(TODAY, MOOD_HAPPY);  // In the morning, from the app menu
    CHECK(!log.Ask(At(TODAY, 18), false) && !log.Ask(At(TODAY, 23), false));
    CHECK(log.Ask(At(TOMORROW, 18), false));

    // Chosen just after midnight, it is the mood of the new day, so that evening does not ask
    MoodLog late;
    CHECK(late.Ask(At(TODAY, 23), false));
    late.Choose(TOMORROW, MOOD_SAD);
    CHECK(!late.Of(TODAY) && !late.Ask(At(TOMORROW, 18), false));

    // A mood can also be chosen after "Not today"
    MoodLog skipped;
    CHECK(skipped.Ask(At(TODAY, 18), false) && !skipped.Skip(At(TODAY, 18)));
    CHECK(skipped.Choose(TODAY, MOOD_NEUTRAL) && skipped.Of(TODAY) == MOOD_NEUTRAL);

    // Clearing forgets the moods, and not that today was asked
    skipped.Clear();
    CHECK(!skipped.Ask(At(TODAY, 20), false) && skipped.Ask(At(TOMORROW, 20), false));
}

static void A_year_of_moods_is_kept() {
    static_assert(MOST_MOODS >= 366);
    const auto mood = [](int day) { return static_cast<Mood>(day % 3); };
    MoodLog log;
    for (int day = 0; day < 400; day++) {
        log.Choose(TODAY + days(day), mood(day));
    }
    CHECK(log.Days().size() == MOST_MOODS && log.Days().front().day == TODAY + days(400 - MOST_MOODS));
    CHECK(log.Days().back().day == TODAY + days(399) && log.Of(TODAY + days(399)) == mood(399));
    CHECK(!log.Of(TODAY + days(400 - MOST_MOODS - 1)));

    // Full, and the clock is behind all of them: the newest choice is not the one that goes
    CHECK(log.Choose(TODAY, MOOD_SAD) && log.Of(TODAY) == MOOD_SAD && log.Days().size() == MOST_MOODS);

    MoodLog loaded;
    CHECK(loaded.Parse(log.Format()) && loaded.Format() == log.Format() && loaded.Days().size() == MOST_MOODS);
    CHECK(log.Format().size() < 10000);
}

// 2026-12-31 is a Thursday
static void The_chart_has_weeks_from_monday() {
    const sys_days monday = Date(2026, 12, 28);
    MoodLog log;

    // Before the first mood there is only the present week
    std::optional<MoodWeek> week = log.Week(TODAY, 0);
    CHECK(week && week->monday == monday && week->days == 4 && week->present && !week->earlier);
    CHECK(std::none_of(week->moods.begin(), week->moods.end(), [](const auto& mood) { return mood.has_value(); }));
    CHECK(!log.Week(TODAY, 1) && !log.Week(TODAY, -1));

    log.Choose(monday, MOOD_SAD);
    log.Choose(TODAY, MOOD_HAPPY);
    log.Choose(TOMORROW, MOOD_NEUTRAL);  // While the clock was ahead
    week = log.Week(TODAY, 0);
    CHECK(week && week->moods[0] == MOOD_SAD && !week->moods[1] && !week->moods[2] && week->moods[3] == MOOD_HAPPY);
    CHECK(!week->moods[4] && !week->earlier && !log.Week(TODAY, 1));

    // Three weeks back, to a Sunday, with nothing in between
    log.Choose(monday - days(15), MOOD_NEUTRAL);
    CHECK(log.Week(TODAY, 0)->earlier);
    for (int ago = 1; ago <= 3; ago++) {
        week = log.Week(TODAY, ago);
        CHECK(week && week->monday == monday - weeks(ago) && week->days == 7 && !week->present);
        CHECK(week->earlier == (ago < 3) && week->moods[6].has_value() == (ago == 3));
    }
    CHECK(week->moods[6] == MOOD_NEUTRAL && !log.Week(TODAY, 4));

    // Every day of a week belongs to it, also across the new year, and the next Monday starts another
    for (int day = 0; day < 7; day++) {
        week = log.Week(monday + days(day), 0);
        CHECK(week && week->monday == monday && week->days == day + 1);
    }
    week = log.Week(monday + days(7), 0);
    CHECK(week && week->monday == Date(2027, 1, 4) && week->days == 1 && week->earlier);
}

static void Without_the_date_the_chart_starts_at_the_last_mood() {
    MoodLog log;
    CHECK(!log.Week(std::nullopt, 0));
    log.Choose(TODAY, MOOD_HAPPY);
    log.Choose(TODAY - days(7), MOOD_SAD);
    std::optional<MoodWeek> week = log.Week(std::nullopt, 0);
    CHECK(week && week->days == 4 && week->moods[3] == MOOD_HAPPY && !week->present && week->earlier);
    week = log.Week(std::nullopt, 1);
    CHECK(week && week->days == 7 && week->moods[3] == MOOD_SAD && !week->present && !week->earlier);
    CHECK(!log.Week(std::nullopt, 2));
}

static void The_chart_goes_back_as_far_as_moods_are_kept() {
    MoodLog log;
    for (int day = 0; day < 400; day++) {
        log.Choose(TODAY + days(day), MOOD_HAPPY);
    }
    const sys_days today = TODAY + days(399);
    int shown = 0;
    int ago = 0;
    for (std::optional<MoodWeek> week; (week = log.Week(today, ago)); ago++) {
        CHECK(week->earlier == log.Week(today, ago + 1).has_value());
        shown += (int)std::count_if(week->moods.begin(), week->moods.end(), [](const auto& mood) { return mood.has_value(); });
    }
    CHECK(shown == (int)MOST_MOODS && ago >= 52);
}

static void Moods_are_saved_and_loaded() {
    MoodLog log;
    log.Choose(TODAY, MOOD_SAD);
    log.Choose(TOMORROW, MOOD_HAPPY);
    log.Choose(TODAY - days(1), MOOD_NEUTRAL);
    CHECK(log.Format() == "mood 1\nday 2026-12-30 neutral\nday 2026-12-31 sad\nday 2027-01-01 happy\n");
    log.Ask(At(TOMORROW + days(1), 18), false);
    MoodLog loaded;
    CHECK(loaded.Parse(log.Format()) && loaded.Format() == log.Format());

    // Lines that make no sense are left out, and the others stay
    CHECK(loaded.Parse("mood 1\nday 2026-02-30 sad\nday 2026-01-01 grumpy\nday 2026-01-02\nday 2026-01-03 \n"
                       "day 2026-01-04-happy\nday \nday 2026-01-05 happy\nday 2026-01-05 sad\nday 2026-01-06 neutral"));
    CHECK(loaded.Format() == "mood 1\nday 2026-01-05 sad\nday 2026-01-06 neutral\n");
}

// ---- The service ----

static void Wait() { std::this_thread::sleep_for(100ms); }

static std::string Saved() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_file;
}

static int Messages() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return (int)s_messages.size();
}

static int Saves() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_saves;
}

static void Publish_Alarm(bool alarm, bool timer) {
    Event event = {EVENT_ALARM, {}};
    event.alarm.alarm = alarm;
    event.alarm.timer = timer;
    Events_Publish(event);
}

static void Publish_Upload(UploadState state) {
    Event event = {EVENT_UPLOAD, {}};
    event.upload.state = state;
    Events_Publish(event);
}

static EventInbox s_news("Test", {EVENT_MOOD});

static void The_service_asks_and_remembers() {
    // Nobody knows yet if today was asked
    s_load_waits = true;
    Set_Time(TODAY, 19);
    CHECK(Mood_Start());
    Wait();
    CHECK(!Mood_Ask(false));
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_load_waits = false;
        s_local = 0;
    }
    Wait();
    Event event;
    CHECK(s_news.Receive(&event, 0) && Saves() == 0);

    CHECK(!Mood_Ask(false));  // The time is unknown
    Mood_Skip();
    Set_Time(TODAY, 17, 59, 59);
    CHECK(!Mood_Ask(false));
    Set_Time(TODAY, 18);
    CHECK(!Mood_Ask(true));

    Publish_Alarm(true, false);
    CHECK(!Mood_Ask(false));
    Publish_Alarm(false, true);
    CHECK(!Mood_Ask(false));
    Publish_Alarm(false, false);
    for (const UploadState state : {UPLOAD_STARTING, UPLOAD_ON}) {
        Publish_Upload(state);
        CHECK(!Mood_Ask(false));
    }
    Publish_Upload(UPLOAD_OFF);
    SETTING_ASK_MOOD.Set(false);
    CHECK(!Mood_Ask(false));
    SETTING_ASK_MOOD.Set(true);
    Wait();
    CHECK(Saves() == 0 && !s_news.Receive(&event, 0));  // None of these counted

    CHECK(Mood_Ask(false) && !Mood_Ask(false));
    Wait();
    CHECK(Saved() == "mood 1\nasked 2026-12-31\n" && Saves() == 1 && s_news.Receive(&event, 0));
    Mood_Skip();  // Nothing new
    Set_Time(TOMORROW, 0, 5);
    Mood_Skip();  // Nor after midnight, so it asks again in the evening
    Wait();
    CHECK(Saves() == 1);

    // A save that fails still counts until a restart, and is not tried over and over
    s_save_fails = true;
    Set_Time(TOMORROW, 18);
    CHECK(Mood_Ask(false));
    Wait();
    CHECK(Saves() == 2);
    CHECK(!Mood_Ask(false));
    s_save_fails = false;
    Set_Time(Date(2027, 1, 2), 18);
    CHECK(Mood_Ask(false));
    Wait();
    CHECK(Saved() == "mood 1\nasked 2027-01-02\n");

    // The clock was put back while the question was open
    Set_Time(TODAY, 12);
    Mood_Skip();
    Wait();
    CHECK(Saved() == "mood 1\nasked 2026-12-31\n");
    Set_Time(TODAY, 18);
    CHECK(!Mood_Ask(false));
}

static void The_service_keeps_the_moods() {
    // Until the file is read it could hold another mood of today
    s_load_waits = true;
    Set_Time(TODAY, 9);
    CHECK(Mood_Start());
    Wait();
    CHECK(!Mood_Choose(MOOD_SAD) && !Mood_Today() && !Mood_HasHistory());
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_load_waits = false;
        s_local = 0;
    }
    Wait();
    Event event;
    s_news.Receive(&event, 0);

    // Without the date nothing is kept
    CHECK(!Mood_Choose(MOOD_SAD) && !Mood_Today() && !Mood_HasHistory());
    Wait();
    CHECK(Saves() == 0 && !s_news.Receive(&event, 0));

    Set_Time(TODAY, 9);
    CHECK(!Mood_Today());
    CHECK(Mood_Choose(MOOD_SAD) && Mood_Today() == MOOD_SAD && Mood_HasHistory());
    Wait();
    CHECK(Saved() == "mood 1\nday 2026-12-31 sad\n" && Saves() == 1 && s_news.Receive(&event, 0));
    CHECK(Mood_Choose(MOOD_SAD));  // The same again is fine, and nothing new
    Wait();
    CHECK(Saves() == 1 && !s_news.Receive(&event, 0));
    CHECK(Mood_Choose(MOOD_HAPPY) && Mood_Today() == MOOD_HAPPY);
    Wait();
    CHECK(Saved() == "mood 1\nday 2026-12-31 happy\n");
    Set_Time(TODAY, 18);
    CHECK(!Mood_Ask(false));

    // From midnight on it is another day, and yesterday stays as it was
    Set_Time(TODAY, 23, 59, 59);
    CHECK(Mood_Today() == MOOD_HAPPY);
    Set_Time(TOMORROW, 0);
    CHECK(!Mood_Today() && Mood_Choose(MOOD_NEUTRAL));
    const std::vector<MoodDay> kept = Mood_Days();
    CHECK(kept.size() == 2 && kept[0].day == TODAY && kept[0].mood == MOOD_HAPPY);
    CHECK(kept.size() == 2 && kept[1].day == TOMORROW && kept[1].mood == MOOD_NEUTRAL);
    Wait();
    CHECK(Messages() == 0);

    // A save that fails is told once, until it works again
    s_save_fails = true;
    CHECK(Mood_Choose(MOOD_SAD));
    Wait();
    CHECK(Mood_Choose(MOOD_HAPPY) && Mood_Today() == MOOD_HAPPY);
    Wait();
    CHECK(Messages() == 1 && s_messages.back() == "Mood not saved");
    s_save_fails = false;
    CHECK(Mood_Choose(MOOD_NEUTRAL));
    Wait();
    CHECK(Saved() == "mood 1\nday 2026-12-31 happy\nday 2027-01-01 neutral\n" && Messages() == 1);

    CHECK(Mood_Week(0) && Mood_Week(0)->present);
    Mood_Clear();
    CHECK(!Mood_Today() && !Mood_HasHistory() && Mood_Days().empty());
    CHECK(Mood_Week(0) && !Mood_Week(0)->earlier && !Mood_Week(1));
    Wait();
    CHECK(Saved() == "mood 1\n");
    const int saves = Saves();
    Mood_Clear();
    Wait();
    CHECK(Saves() == saves);
}

static void Asked_before_a_restart() {
    s_file = "mood 1\nasked 2026-12-31\nday 2026-12-30 sad\nday 2026-12-31 neutral\n";
    s_load = STORAGE_LOADED;
    CHECK(Mood_Start());
    Wait();
    Set_Time(TODAY, 20);
    CHECK(!Mood_Ask(false));
    CHECK(Mood_Today() == MOOD_NEUTRAL && Mood_Days().size() == 2 && Mood_HasHistory());
    Set_Time(TOMORROW, 20);
    CHECK(Mood_Ask(false));
    CHECK(!Mood_Today() && Mood_Choose(MOOD_HAPPY));
    Wait();
    CHECK(Saved() == "mood 1\nasked 2027-01-01\nday 2026-12-30 sad\nday 2026-12-31 neutral\nday 2027-01-01 happy\n");
    CHECK(Messages() == 0);
}

static void A_file_that_cannot_be_read_is_left_alone() {
    s_file = "mood 9\nSomething from newer firmware\n";
    s_load = STORAGE_LOADED;
    CHECK(Mood_Start());
    Wait();
    Set_Time(TODAY, 20);
    CHECK(Messages() == 1 && s_messages.back() == "Moods not loaded");
    CHECK(Mood_Ask(false) && !Mood_Ask(false));
    CHECK(Mood_Choose(MOOD_HAPPY) && Mood_Today() == MOOD_HAPPY);  // Until a restart
    Wait();
    CHECK(Saves() == 0 && Messages() == 1);

    // Until the user wants to be rid of all of it
    Mood_Clear();
    Wait();
    CHECK(Saved() == "mood 1\nasked 2026-12-31\n" && Messages() == 1);
    CHECK(Mood_Choose(MOOD_SAD));
    Wait();
    CHECK(Saved() == "mood 1\nasked 2026-12-31\nday 2026-12-31 sad\n");
}

int main(int argc, char** argv) {
    g_started = true;  // See refusing_mutex.h
    setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string run = argc > 1 ? argv[1] : "";
    if (run == "restart") {
        Asked_before_a_restart();
    } else if (run == "unreadable") {
        A_file_that_cannot_be_read_is_left_alone();
    } else if (run == "keep") {
        The_service_keeps_the_moods();
    } else {
        It_asks_once_a_day_from_18_00();
        Busy_or_without_the_time_it_asks_at_a_later_wake();
        Skipping_is_for_the_day_of_the_question();
        Skipping_with_another_clock_than_when_it_asked();
        A_clock_that_jumps_neither_repeats_nor_silences_it();
        The_log_is_saved_and_loaded();
        A_day_has_one_mood_and_only_the_last_counts();
        It_does_not_ask_on_a_day_that_has_a_mood();
        A_year_of_moods_is_kept();
        The_chart_has_weeks_from_monday();
        Without_the_date_the_chart_starts_at_the_last_mood();
        The_chart_goes_back_as_far_as_moods_are_kept();
        Moods_are_saved_and_loaded();
        The_service_asks_and_remembers();
    }
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The mood task never ends
}
