// Tests for the to-do list: its rules, and the service with a pretend clock and storage. See CMakeLists.txt for how to
// run them. With the argument "off" the device was off over midnight, and with "unreadable" the saved file cannot be read.
//
// MSVC's C library cannot read the rules of time zones, so the pretend clock has the changes of a few zones in 2027.
#include "ClockService.h"
#include "Events.h"
#include "Messages.h"
#include "Services.h"
#include "Storage.h"
#include "TodoList.h"
#include "TodoService.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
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

static time_t At(int year_number, unsigned month_number, unsigned day_number, int hour = 0, int minute = 0, int second = 0) {
    const sys_days date = year(year_number) / month(month_number) / day(day_number);
    return (time_t)(seconds(date.time_since_epoch()) + hours(hour) + minutes(minute) + seconds(second)).count();
}

static sys_days Date(int year_number, unsigned month_number, unsigned day_number) {
    return year(year_number) / month(month_number) / day(day_number);
}

// ---- The clock, the storage and the messages ----

// The hours ahead of UTC, and when daylight saving starts and ends, in UTC
struct Zone {
    int standard;
    time_t spring;
    time_t autumn;
};
static const Zone NEW_YORK = {-5, At(2027, 3, 14, 7), At(2027, 11, 7, 6)};
static const Zone LONDON = {0, At(2027, 3, 28, 1), At(2027, 10, 31, 1)};
// South of the equator, so its summer ends before it starts. Its clocks change at midnight
static const Zone SANTIAGO = {-4, At(2027, 9, 5, 4), At(2027, 4, 4, 3)};

static std::mutex s_mutex;
static time_t s_utc = 0;  // 0: the time cannot be trusted
static Zone s_zone = NEW_YORK;
static std::string s_file;
static bool s_has_file = false;
static StorageLoadResult s_load = STORAGE_LOADED;
static bool s_save_fails = false;
static int s_saves = 0;
static std::vector<std::string> s_messages;

bool Clock_Now(time_t* utc) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_utc != 0) {
        *utc = s_utc;
    }
    return s_utc != 0;
}

struct tm Clock_ToLocal(time_t utc) {
    Zone zone;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        zone = s_zone;
    }
    const bool daylight = zone.spring < zone.autumn ? utc >= zone.spring && utc < zone.autumn
                                                    : utc < zone.autumn || utc >= zone.spring;
    const seconds local = seconds(utc) + hours(zone.standard + (daylight ? 1 : 0));
    const sys_days date = floor<days>(sys_seconds(local));
    const year_month_day ymd(date);
    const hh_mm_ss<seconds> clock(sys_seconds(local) - date);
    struct tm result = {};
    result.tm_year = (int)ymd.year() - 1900;
    result.tm_mon = (int)(unsigned)ymd.month() - 1;
    result.tm_mday = (int)(unsigned)ymd.day();
    result.tm_hour = (int)clock.hours().count();
    result.tm_min = (int)clock.minutes().count();
    result.tm_sec = (int)clock.seconds().count();
    return result;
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
    std::lock_guard<std::mutex> lock(s_mutex);
    CHECK(strcmp(name, "todo.txt") == 0);
    if (s_load != STORAGE_LOADED) {
        return s_load;
    }
    if (!s_has_file) {
        return STORAGE_NO_FILE;
    }
    *contents = s_file;
    return STORAGE_LOADED;
}

bool Storage_Save(const char* name, const std::string& contents) {
    std::lock_guard<std::mutex> lock(s_mutex);
    CHECK(strcmp(name, "todo.txt") == 0);
    s_saves++;
    if (s_save_fails) {
        return false;
    }
    s_file = contents;
    s_has_file = true;
    return true;
}

void Message_Show(const char* title, const char* text, const char*) {
    std::lock_guard<std::mutex> lock(s_mutex);
    CHECK(strlen(text) <= 90);
    s_messages.push_back(title);
}

// ---- The list ----

static std::vector<bool> Ticks(const std::vector<Todo>& items) {
    std::vector<bool> ticks;
    for (const Todo& item : items) {
        ticks.push_back(item.ticked);
    }
    return ticks;
}

static void Items_are_added_changed_and_removed() {
    TodoList list;
    CHECK(list.Add("  Make bed  ") && list.Items()[0].text == "Make bed" && !list.Items()[0].ticked);
    CHECK(!list.Add("") && !list.Add("   ") && !list.Add("\n\t"));
    CHECK(list.Add("Two\nlines\t") && list.Items()[1].text == "Twolines");
    const uint32_t first = list.Items()[0].id;
    CHECK(first != list.Items()[1].id);
    CHECK(list.SetTicked(first, true, 0s) && !list.SetTicked(first, true, 0s) && !list.SetTicked(999, true, 0s));
    CHECK(list.Edit(first, "Make the bed") && list.Items()[0].text == "Make the bed" && list.Items()[0].ticked);
    CHECK(!list.Edit(first, "Make the bed") && !list.Edit(999, "Nothing"));
    CHECK(list.Edit(first, "  ") && list.Items().size() == 1);  // Cleared, so deleted
    CHECK(!list.Remove(first) && list.Remove(list.Items()[0].id) && list.Items().empty());

    for (size_t i = 0; i < MOST_TODOS; i++) {
        CHECK(list.Add("Item"));
    }
    CHECK(!list.Add("One too many") && list.Items().size() == 20);

    TodoList long_texts;
    CHECK(long_texts.Add(std::string(100, 'a')) && long_texts.Items()[0].text == std::string(LONGEST_TODO, 'a'));
    // Cut between characters, not inside one: the é takes 2 bytes, at 39 and 40
    CHECK(long_texts.Add(std::string(39, 'a') + "\xC3\xA9") && long_texts.Items()[1].text == std::string(39, 'a'));
}

static void The_list_is_saved_and_loaded() {
    TodoList list;
    list.SetToday(Date(2026, 12, 26), 100s, 0s);
    list.Add("Make bed");
    list.Add("Read 2 chapters");
    list.SetTicked(list.Items()[1].id, true, 0s);
    CHECK(list.Format() == "todo 1\nday 2026-12-26\nitem 0 Make bed\nitem 1 Read 2 chapters\n");
    list.SetTicked(list.Items()[0].id, true, 0s);

    TodoList loaded;
    CHECK(loaded.Parse(list.Format()));
    CHECK(loaded.Format() == list.Format());
    CHECK(loaded.Items().size() == 2 && loaded.Items()[1].text == "Read 2 chapters" && loaded.Items()[1].ticked);
    CHECK(loaded.FinishedDays() == std::vector<sys_days>{Date(2026, 12, 26)});

    CHECK(!loaded.Parse("") && !loaded.Parse("todo 2\nitem 0 From the future\n") && !loaded.Parse("\x01\x02garbage"));
    CHECK(loaded.Format() == list.Format());  // Left as it was
    CHECK(loaded.Parse("todo 1\nday nonsense\nitem 0\nitem 7 No\nitem 1 Yes\ndone 2026-02-30\nmore\n\n"));
    CHECK(loaded.Format() == "todo 1\nitem 1 Yes\n");
}

static void A_new_day_clears_the_ticks_and_keeps_the_items() {
    TodoList list;
    bool cleared = false;
    CHECK(list.SetToday(Date(2026, 12, 31), 0s, 0s, &cleared) && !cleared);
    CHECK(!list.SetToday(Date(2026, 12, 31), 1s, 1s, &cleared));
    list.Add("A");
    list.Add("B");
    list.SetTicked(list.Items()[0].id, true, 2s);
    CHECK(list.SetToday(Date(2027, 1, 1), 0s, 3s, &cleared) && cleared);
    CHECK(list.Items().size() == 2 && Ticks(list.Items()) == std::vector<bool>({false, false}));

    // An earlier date means that the time was wrong, or the zone changed. The ticks stay until the next midnight
    list.SetTicked(list.Items()[0].id, true, 4s);
    CHECK(list.SetToday(Date(2026, 12, 31), 0s, 5s, &cleared) && !cleared);
    CHECK(Ticks(list.Items()) == std::vector<bool>({true, false}));
    CHECK(list.SetToday(Date(2027, 1, 1), 0s, 6s, &cleared) && cleared);

    // Also when the clock was far ahead
    list.SetToday(Date(2030, 6, 1), 0s, 7s);
    list.SetToday(Date(2027, 1, 1), 0s, 8s);
    list.SetTicked(list.Items()[0].id, true, 9s);
    CHECK(list.SetToday(Date(2027, 1, 2), 0s, 10s, &cleared) && cleared);
}

static TodoList Saved_Ticked() {
    TodoList list;
    CHECK(list.Parse("todo 1\nday 2026-12-20\nitem 1 A\nitem 0 B\n"));
    return list;
}

static void Nothing_clears_while_the_date_is_unknown() {
    bool cleared = false;
    // Switched on days later, and the time comes 100 seconds after the start, at 9 in the morning
    TodoList list = Saved_Ticked();
    CHECK(list.SetTicked(list.Items()[1].id, true, 50s));
    CHECK(Ticks(list.Items()) == std::vector<bool>({true, true}));
    CHECK(list.SetToday(Date(2026, 12, 26), 9h, 100s, &cleared) && cleared);
    CHECK(Ticks(list.Items()) == std::vector<bool>({false, true}));  // The one made today stays
    CHECK(list.FinishedDays().empty());

    // The same, but the time comes so late that the tick was made before midnight
    list = Saved_Ticked();
    list.SetTicked(list.Items()[1].id, true, 50s);
    list.SetToday(Date(2026, 12, 26), 10min, 50s + 11min, &cleared);
    CHECK(cleared && Ticks(list.Items()) == std::vector<bool>({false, false}));

    // It was the same day all along
    list = Saved_Ticked();
    list.SetTicked(list.Items()[1].id, true, 50s);
    CHECK(list.SetToday(Date(2026, 12, 20), 9h, 100s, &cleared) && !cleared);
    CHECK(list.FinishedDays() == std::vector<sys_days>{Date(2026, 12, 20)});  // Finished before the date was known

    // Finished only with the old ticks, so not today
    list = Saved_Ticked();
    list.SetTicked(list.Items()[1].id, true, 50s);
    list.SetToday(Date(2026, 12, 26), 9h, 100s);
    CHECK(list.FinishedDays().empty());
}

static void Finished_days_are_recorded() {
    TodoList list;
    list.SetToday(Date(2026, 12, 26), 0s, 0s);
    list.Add("A");
    list.Add("B");
    const uint32_t a = list.Items()[0].id;
    const uint32_t b = list.Items()[1].id;
    list.SetTicked(a, true, 0s);
    CHECK(list.FinishedDays().empty());
    list.SetTicked(b, true, 0s);
    CHECK(list.FinishedDays() == std::vector<sys_days>{Date(2026, 12, 26)});
    list.SetTicked(b, false, 0s);  // A wrong tap does not count
    CHECK(list.FinishedDays().empty());
    list.SetTicked(b, true, 0s);
    list.Add("C");  // For another day: today was finished
    CHECK(list.FinishedDays().size() == 1);

    list.SetToday(Date(2026, 12, 27), 0s, 1s);
    CHECK(list.FinishedDays().size() == 1);
    list.SetTicked(a, true, 1s);
    list.SetTicked(b, true, 1s);
    list.Remove(list.Items()[2].id);  // The last one that was left to do
    CHECK((list.FinishedDays() == std::vector<sys_days>{Date(2026, 12, 26), Date(2026, 12, 27)}));

    list.SetToday(Date(2026, 12, 28), 0s, 2s);
    list.Remove(a);
    list.Remove(b);  // An empty list is not a finished one
    CHECK(list.FinishedDays().size() == 2);

    // Only the newest are kept
    list.Add("A");
    for (int i = 0; i < (int)MOST_FINISHED_DAYS + 5; i++) {
        list.SetToday(Date(2027, 1, 1) + days(i), 0s, 3s);
        list.SetTicked(list.Items()[0].id, true, 3s);
    }
    CHECK(list.FinishedDays().size() == MOST_FINISHED_DAYS);
    CHECK(list.FinishedDays().front() == Date(2027, 1, 1) + days(5));
}

static void A_wrong_tap_keeps_a_finished_day() {
    const std::vector<sys_days> first = {Date(2026, 12, 26)};
    TodoList list;
    list.SetToday(Date(2026, 12, 26), 0s, 0s);
    list.Add("A");
    list.SetTicked(list.Items()[0].id, true, 0s);
    list.Add("For tomorrow");
    list.SetTicked(list.Items()[1].id, true, 0s);
    TodoList restarted;
    CHECK(restarted.Parse(list.Format()));
    list.SetTicked(list.Items()[1].id, false, 0s);
    CHECK(list.FinishedDays() == first);

    // Also when the second tap comes after a restart
    restarted.SetToday(Date(2026, 12, 26), 0s, 0s);
    restarted.SetTicked(restarted.Items()[1].id, false, 0s);
    CHECK(restarted.FinishedDays() == first);

    // A list that is not all ticked has nothing to take back
    list.SetTicked(list.Items()[0].id, false, 0s);
    CHECK(list.FinishedDays() == first);

    // Back to a finished day after a change of zone, with the ticks cleared in between
    list.Remove(list.Items()[1].id);
    list.SetToday(Date(2026, 12, 27), 0s, 1s);
    list.SetToday(Date(2026, 12, 26), 0s, 2s);
    list.SetTicked(list.Items()[0].id, true, 2s);
    list.SetTicked(list.Items()[0].id, false, 2s);
    CHECK(list.FinishedDays() == first);

    // And with a tick that was made for the day after it, which is finished too
    list.SetToday(Date(2026, 12, 27), 0s, 3s);
    list.SetTicked(list.Items()[0].id, true, 3s);
    list.SetToday(Date(2026, 12, 26), 0s, 4s);
    list.SetTicked(list.Items()[0].id, false, 4s);
    CHECK((list.FinishedDays() == std::vector<sys_days>{Date(2026, 12, 26), Date(2026, 12, 27)}));
}

// ---- The service ----

static void Set_Time(time_t utc, const Zone& zone = NEW_YORK) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_utc = utc;
        s_zone = zone;
    }
    Event event = {EVENT_CLOCK, {}};  // As the clock service does every second
    Events_Publish(event);
    std::this_thread::sleep_for(100ms);
}

static std::string Saved() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_file;
}

static int Messages() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return (int)s_messages.size();
}

static bool Ticked(size_t item = 0) {
    const std::vector<Todo> items = Todo_Get();
    return item < items.size() && items[item].ticked;
}

static void Tick(size_t item = 0) {
    Todo_SetTicked(Todo_Get()[item].id, true);
    std::this_thread::sleep_for(100ms);
}

static void Start() {
    CHECK(Todo_Start());
    std::this_thread::sleep_for(300ms);
}

static EventInbox s_news("Test", {EVENT_TODO});

static void The_service_keeps_the_list() {
    s_file = "todo 1\nday 2027-03-13\nitem 1 A\nitem 0 B\n";
    s_has_file = true;
    Start();
    Event event;
    CHECK(s_news.Receive(&event, 0));
    CHECK(Todo_Get().size() == 2 && Ticked(0) && !Ticked(1));

    // Nothing clears while the time is unknown
    std::this_thread::sleep_for(1200ms);
    CHECK(Ticked(0) && s_saves == 0);

    CHECK(Todo_Add("C"));
    std::this_thread::sleep_for(100ms);
    CHECK(Saved() == "todo 1\nday 2027-03-13\nitem 1 A\nitem 0 B\nitem 0 C\n");
    CHECK(s_news.Receive(&event, 0));
    Todo_Edit(Todo_Get()[2].id, "See");
    Todo_Edit(Todo_Get()[1].id, "");
    std::this_thread::sleep_for(100ms);
    CHECK(Saved() == "todo 1\nday 2027-03-13\nitem 1 A\nitem 0 See\n");

    // Midnight in New York, on the night when its clocks go forward
    Set_Time(At(2027, 3, 14, 4, 59, 59));  // 23:59:59 on the 13th
    CHECK(Ticked(0));
    Set_Time(At(2027, 3, 14, 5));
    CHECK(!Ticked(0) && Todo_Get().size() == 2);
    CHECK(Saved() == "todo 1\nday 2027-03-14\nitem 0 A\nitem 0 See\n");

    // 2:00 becomes 3:00, which is no new day. The next one starts an hour earlier in UTC
    Set_Time(At(2027, 3, 14, 6, 59, 59));
    Tick();
    Set_Time(At(2027, 3, 14, 7));
    CHECK(Ticked());
    Set_Time(At(2027, 3, 15, 3, 59, 59));
    CHECK(Ticked());
    Set_Time(At(2027, 3, 15, 4));
    CHECK(!Ticked());

    // Autumn: the hour from 1:00 comes twice, and the day is 25 hours long
    Set_Time(At(2027, 11, 7, 4));  // Midnight, in summer time
    Tick();
    Set_Time(At(2027, 11, 7, 5, 30));
    Set_Time(At(2027, 11, 7, 6, 30));
    CHECK(Ticked());
    Set_Time(At(2027, 11, 8, 4, 59, 59));
    CHECK(Ticked());
    Set_Time(At(2027, 11, 8, 5));
    CHECK(!Ticked());

    // Santiago goes back from midnight to 23:00, so the day ends an hour later, once
    Set_Time(At(2027, 4, 4, 2, 59, 59), SANTIAGO);
    Tick();
    Set_Time(At(2027, 4, 4, 3), SANTIAGO);
    CHECK(Ticked());
    Set_Time(At(2027, 4, 4, 3, 59, 59), SANTIAGO);
    CHECK(Ticked());
    Set_Time(At(2027, 4, 4, 4), SANTIAGO);
    CHECK(!Ticked());
    // And in spring the day starts at 1:00
    Set_Time(At(2027, 9, 5, 3, 59, 59), SANTIAGO);
    Tick();
    Set_Time(At(2027, 9, 5, 4), SANTIAGO);
    CHECK(!Ticked());

    // Another zone. 20:00 in New York is already the next day in London
    Set_Time(At(2027, 6, 2, 0));
    Tick();
    Set_Time(At(2027, 6, 2, 0), LONDON);
    CHECK(!Ticked());
    // And back to the day before, which keeps the ticks until its midnight
    Tick();
    Set_Time(At(2027, 6, 2, 0));
    CHECK(Ticked());
    Set_Time(At(2027, 6, 2, 4));
    CHECK(!Ticked());

    // A tick just after midnight goes to the new day, also before the clock's event
    Set_Time(At(2027, 6, 3, 3, 59, 59));
    Tick(1);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_utc = At(2027, 6, 3, 4);
    }
    Tick(0);
    CHECK(Ticked(0) && !Ticked(1));

    // Finishing is recorded for the local day
    Tick(1);
    CHECK(Todo_FinishedDays().back() == Date(2027, 6, 3));
    CHECK(Saved().ends_with("done 2027-06-03\n"));

    // A save that fails is told, and the change is not lost
    CHECK(Messages() == 0);
    s_save_fails = true;
    Todo_Add("D");
    std::this_thread::sleep_for(1500ms);
    CHECK(Messages() == 1);  // Not tried over and over
    Todo_Add("E");  // Tried again at once, and fails again
    std::this_thread::sleep_for(100ms);
    CHECK(Messages() == 1);  // Told once, until a save works
    s_save_fails = false;
    Todo_Add("F");
    std::this_thread::sleep_for(100ms);
    CHECK(Saved().find("item 0 D\nitem 0 E\nitem 0 F\n") != std::string::npos);
    s_save_fails = true;
    Todo_Add("G");
    std::this_thread::sleep_for(100ms);
    CHECK(Messages() == 2);
}

static void Off_over_midnight() {
    s_file = "todo 1\nday 2027-06-01\nitem 1 A\nitem 1 B\ndone 2027-06-01\n";
    s_has_file = true;
    s_utc = At(2027, 6, 3, 12);
    Start();
    CHECK(Todo_Get().size() == 2 && !Ticked(0) && !Ticked(1));
    CHECK(Saved() == "todo 1\nday 2027-06-03\nitem 0 A\nitem 0 B\ndone 2027-06-01\n");
}

static void A_list_that_cannot_be_read_is_left_alone() {
    s_file = "todo 9\nSomething from newer firmware\n";
    s_has_file = true;
    s_utc = At(2027, 6, 3, 12);
    Start();
    CHECK(Todo_Get().empty() && Messages() == 1);
    CHECK(Todo_Add("A"));
    std::this_thread::sleep_for(1200ms);
    CHECK(Todo_Get().size() == 1 && s_saves == 0);
}

int main(int argc, char** argv) {
    g_started = true;  // See refusing_mutex.h
    setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string run = argc > 1 ? argv[1] : "";
    if (run == "off") {
        Off_over_midnight();
    } else if (run == "unreadable") {
        A_list_that_cannot_be_read_is_left_alone();
    } else {
        Items_are_added_changed_and_removed();
        The_list_is_saved_and_loaded();
        A_new_day_clears_the_ticks_and_keeps_the_items();
        Nothing_clears_while_the_date_is_unknown();
        Finished_days_are_recorded();
        A_wrong_tap_keeps_a_finished_day();
        The_service_keeps_the_list();
    }
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The to-do task never ends
}
