// Tests for the messages that the device leaves: when each one comes, and the service with a pretend clock, to-do list and
// storage. See CMakeLists.txt for how to run them. With the argument "restart" the service starts with messages that were
// saved, and with "unreadable" with a file that it cannot read.
#include "ClockService.h"
#include "Events.h"
#include "Mailbox.h"
#include "MailboxService.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "Storage.h"
#include "TodoService.h"
#include "TodoStreak.h"

#include <chrono>
#include <cstdio>
#include <cstring>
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

static constexpr sys_days FRIDAY = 2027y / 1 / 1;
static constexpr sys_days THURSDAY = 2027y / 1 / 7;
static constexpr int BEDTIME = 20 * 60 + 30;

// ---- What the service needs ----

static std::mutex s_mutex;
static sys_seconds s_local = {};  // What the clock shows. The epoch: the time cannot be trusted
static std::vector<sys_days> s_finished;
static std::string s_file;
static bool s_has_file = false;
static bool s_save_fails = false;
static int s_saves = 0;

bool Clock_Now(time_t* utc) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_local == sys_seconds()) {
        return false;
    }
    *utc = (time_t)s_local.time_since_epoch().count();
    return true;
}

// The pretend time zone is that of UTC
struct tm Clock_ToLocal(time_t utc) {
    const sys_seconds local{seconds(utc)};
    const year_month_day date(floor<days>(local));
    const hh_mm_ss<seconds> clock(local - floor<days>(local));
    struct tm result = {};
    result.tm_year = (int)date.year() - 1900;
    result.tm_mon = (int)(unsigned)date.month() - 1;
    result.tm_mday = (int)(unsigned)date.day();
    result.tm_hour = (int)clock.hours().count();
    result.tm_min = (int)clock.minutes().count();
    result.tm_sec = (int)clock.seconds().count();
    return result;
}

std::vector<sys_days> Todo_FinishedDays() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_finished;
}

bool Service_StartTask(const char*, void (*run)(), uint32_t stack_bytes, unsigned) {
    CHECK(stack_bytes >= 4096);
    std::thread(run).detach();
    return true;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

StorageLoadResult Storage_Load(const char* name, std::string* contents) {
    std::lock_guard<std::mutex> lock(s_mutex);
    CHECK(strcmp(name, "mailbox.txt") == 0);
    if (!s_has_file) {
        return STORAGE_NO_FILE;
    }
    *contents = s_file;
    return STORAGE_LOADED;
}

bool Storage_Save(const char* name, const std::string& contents) {
    std::lock_guard<std::mutex> lock(s_mutex);
    CHECK(strcmp(name, "mailbox.txt") == 0);
    s_saves++;
    if (!s_save_fails) {
        s_file = contents;
        s_has_file = true;
    }
    return !s_save_fails;
}

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char*, int32_t*) { return false; }
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }

// ---- The streak ----

static std::vector<sys_days> Days(sys_days first, int count) {
    std::vector<sys_days> result;
    for (int i = 0; i < count; i++) {
        result.push_back(first + days(i));
    }
    return result;
}

static void Days_in_a_row_are_counted() {
    CHECK(TodoStreak_Until({}, FRIDAY) == 0 && TodoStreak_Longest({}) == 0);

    const std::vector<sys_days> three = Days(FRIDAY, 3);
    CHECK(TodoStreak_Until(three, FRIDAY + days(2)) == 3);
    CHECK(TodoStreak_Until(three, FRIDAY + days(3)) == 3);  // Today can still be finished
    CHECK(TodoStreak_Until(three, FRIDAY + days(4)) == 0);
    CHECK(TodoStreak_Until(three, FRIDAY + days(1)) == 2);  // The clock went back
    CHECK(TodoStreak_Until(three, FRIDAY) == 1);
    CHECK(TodoStreak_Until(three, FRIDAY - days(1)) == 0);
    CHECK(TodoStreak_Longest(three) == 3);

    std::vector<sys_days> gap = Days(FRIDAY, 5);
    gap.push_back(FRIDAY + days(6));
    gap.push_back(FRIDAY + days(7));
    CHECK(TodoStreak_Until(gap, FRIDAY + days(7)) == 2 && TodoStreak_Longest(gap) == 5);

    // Over the end of a month and a year
    CHECK(TodoStreak_Until(Days(sys_days(2026y / 12 / 28), 7), sys_days(2027y / 1 / 3)) == 7);
}

// ---- The messages ----

static std::string Kinds(const Mailbox& mailbox) {
    static const char LETTERS[] = {'d', 'C', 'S', 'b', 't'};
    std::string kinds;
    for (const Mail& mail : mailbox.Mails()) {
        kinds += LETTERS[(int)mail.kind];
    }
    return kinds;
}

// The clock runs from one time to the other, and the device looks every minute
static void Run(Mailbox& mailbox, sys_seconds from, sys_seconds to, const std::vector<sys_days>& finished = {},
                bool turned_on = true, int bedtime = BEDTIME) {
    for (sys_seconds now = from; now < to; now += 1min) {
        mailbox.Update(now, finished, turned_on, bedtime);
    }
    mailbox.Update(to, finished, turned_on, bedtime);
}

static void A_finished_list_is_praised_once_a_day() {
    Mailbox mailbox;
    CHECK(!mailbox.Update(FRIDAY + 9h, {}, true, BEDTIME));
    CHECK(mailbox.Update(FRIDAY + 10h, {FRIDAY}, true, BEDTIME));
    CHECK(Kinds(mailbox) == "d" && mailbox.Unread() == 1);
    CHECK(!mailbox.Update(FRIDAY + 10h + 1min, {FRIDAY}, true, BEDTIME));
    mailbox.Update(FRIDAY + 11h, {}, true, BEDTIME);  // One item was unticked, and ticked again
    CHECK(!mailbox.Update(FRIDAY + 12h, {FRIDAY}, true, BEDTIME));
    CHECK(Kinds(mailbox) == "d");

    // Not for a day that is over
    CHECK(!mailbox.Update(FRIDAY + days(3), {FRIDAY, FRIDAY + days(2)}, true, BEDTIME));
    mailbox.Update(FRIDAY + days(3) + 8h, {FRIDAY, FRIDAY + days(2), FRIDAY + days(3)}, true, BEDTIME);
    CHECK(Kinds(mailbox) == "dd");

    // Finished before the time was known: it comes with the time, if that is still the same day
    Mailbox late;
    CHECK(!late.Update(std::nullopt, {}, true, BEDTIME));
    CHECK(late.Update(FRIDAY + 9h, {FRIDAY}, true, BEDTIME) && Kinds(late) == "d");
}

static void Seven_days_in_a_row_unlock_the_colours() {
    Mailbox mailbox;
    std::vector<sys_days> finished;
    std::string expected;
    for (int day = 0; day < 23; day++) {
        CHECK(mailbox.ColoursUnlocked() == (day >= 7));
        finished.push_back(FRIDAY + days(day));
        mailbox.Update(FRIDAY + days(day) + 9h, finished, true, BEDTIME);
        expected += day == 6 ? 'C' : day == 13 || day == 20 ? 'S' : 'd';
        CHECK(Kinds(mailbox) == expected.substr(expected.size() - std::min<size_t>(expected.size(), 10)));
    }

    // A missed day starts again, but the colours stay, and the first praise does not come a second time
    finished = Days(FRIDAY + days(30), 6);
    mailbox.Update(FRIDAY + days(35) + 9h, finished, true, BEDTIME);
    CHECK(mailbox.ColoursUnlocked() && Kinds(mailbox).back() == 'd');
    finished.push_back(FRIDAY + days(36));
    mailbox.Update(FRIDAY + days(36) + 9h, finished, true, BEDTIME);
    CHECK(Kinds(mailbox).back() == 'S');

    // Unticking takes the day back from the list, and not the colours
    finished.clear();
    mailbox.Update(FRIDAY + days(36) + 10h, finished, true, BEDTIME);
    CHECK(mailbox.ColoursUnlocked());
}

// The to-do list keeps only so many days, and the praise must go on after that
static void The_praise_goes_on_for_years() {
    Mailbox mailbox;
    int sevens = 0;
    for (int day = 0; day < 700; day++) {
        const int kept = std::min(day + 1, (int)MOST_FINISHED_DAYS);
        mailbox.Update(FRIDAY + days(day) + 9h, Days(FRIDAY + days(day + 1 - kept), kept), true, BEDTIME);
        const MailKind kind = mailbox.Mails().back().kind;
        CHECK((kind != MailKind::TODO_DONE) == (day % 7 == 6));
        sevens += kind != MailKind::TODO_DONE;
    }
    CHECK(sevens == 100);
}

static void The_colours_are_unlocked_by_the_past_too() {
    // Days from before there were messages, or after their file was lost. Also while the time is unknown
    Mailbox mailbox;
    CHECK(mailbox.Update(std::nullopt, Days(FRIDAY, 7), true, BEDTIME));
    CHECK(mailbox.ColoursUnlocked() && mailbox.Mails().empty());
    CHECK(!mailbox.Update(std::nullopt, {}, true, BEDTIME) && mailbox.ColoursUnlocked());

    // Told the next time that the list is finished
    mailbox.Update(FRIDAY + days(7) + 9h, Days(FRIDAY, 8), true, BEDTIME);
    CHECK(Kinds(mailbox) == "C");
}

static void Bedtime_comes_every_day() {
    Mailbox mailbox;
    Run(mailbox, FRIDAY + 12h, FRIDAY + 20h + 29min);
    CHECK(mailbox.Mails().empty());
    CHECK(mailbox.Update(FRIDAY + 20h + 30min, {}, true, BEDTIME));
    CHECK(Kinds(mailbox) == "b" && mailbox.Mails()[0].minute == BEDTIME);
    Run(mailbox, FRIDAY + 20h + 31min, FRIDAY + days(3));
    CHECK(Kinds(mailbox) == "bbb");

    // Another time, also one just after or just before midnight
    for (const int bedtime : {0, 1, 5 * 60, 23 * 60 + 59}) {
        Mailbox other;
        Run(other, FRIDAY + 12h + 10s, FRIDAY + days(2) + 12h, {}, true, bedtime);
        CHECK(Kinds(other) == "bb" && other.Mails()[0].minute == bedtime);
    }

    // Changed after it came: only one for each day. Changed to a time that is over already: not today
    Mailbox changed;
    Run(changed, FRIDAY + 20h, FRIDAY + 21h);
    Run(changed, FRIDAY + 21h, FRIDAY + 23h, {}, true, 22 * 60);
    CHECK(Kinds(changed) == "b");
    Run(changed, FRIDAY + 23h, FRIDAY + days(1) + 19h, {}, true, 22 * 60);
    Run(changed, FRIDAY + days(1) + 19h, FRIDAY + days(1) + 23h, {}, true, 18 * 60);
    CHECK(Kinds(changed) == "b");
}

static void Thursday_afternoon_comes_once_a_week() {
    Mailbox mailbox;
    Run(mailbox, THURSDAY, THURSDAY + 15h + 59min, {}, true, 0);
    CHECK(Kinds(mailbox).empty());
    Run(mailbox, THURSDAY + 16h, THURSDAY + 17h, {}, true, 0);
    CHECK(Kinds(mailbox) == "t");
    int thursdays = 0;
    for (int day = 1; day <= 14; day++) {
        Mailbox one;
        Run(one, THURSDAY + days(day) + 12h, THURSDAY + days(day) + 18h);
        thursdays += Kinds(one) == "t";
        CHECK(Kinds(one).empty() || day % 7 == 0);
    }
    CHECK(thursdays == 2);

    // Both at the same minute
    Mailbox both;
    Run(both, THURSDAY + 15h, THURSDAY + 17h, {}, true, 16 * 60);
    CHECK(Kinds(both) == "tb");
}

static void What_passed_unseen_is_left_out() {
    // Switched on, or the time became known, just after it
    Mailbox mailbox;
    mailbox.Update(std::nullopt, {}, true, BEDTIME);
    Run(mailbox, THURSDAY + 20h + 30min + 1s, THURSDAY + 23h);
    CHECK(mailbox.Mails().empty());

    // The clock was wrong, or in another time zone, and is set forward by hours
    Run(mailbox, THURSDAY + days(1) + 10h, THURSDAY + days(1) + 12h);
    Run(mailbox, THURSDAY + days(1) + 21h, THURSDAY + days(1) + 23h);
    CHECK(mailbox.Mails().empty());

    // A small correction skips nothing
    Run(mailbox, THURSDAY + days(2) + 20h, THURSDAY + days(2) + 20h + 29min);
    mailbox.Update(THURSDAY + days(2) + 20h + 35min, {}, true, BEDTIME);
    CHECK(Kinds(mailbox) == "b");
}

static void Going_back_in_time_repeats_nothing() {
    Mailbox mailbox;
    Run(mailbox, THURSDAY + 15h, THURSDAY + 21h, {THURSDAY});
    CHECK(Kinds(mailbox) == "dtb");
    Run(mailbox, THURSDAY + 14h, THURSDAY + 22h, {THURSDAY});
    CHECK(Kinds(mailbox) == "dtb");

    // Past midnight, such as after a flight to the west just after today's list was finished
    const std::vector<sys_days> both = {THURSDAY, THURSDAY + days(1)};
    mailbox.Update(THURSDAY + days(1) + 1h, both, true, BEDTIME);
    CHECK(Kinds(mailbox) == "dtbd");
    Run(mailbox, THURSDAY + 19h, THURSDAY + days(1) + 2h, both);
    CHECK(Kinds(mailbox) == "dtbd");

    // A clock that was years ahead does not keep the messages away
    mailbox.Update(THURSDAY + days(3000), {THURSDAY + days(3000)}, true, BEDTIME);
    const size_t before = mailbox.Mails().size();
    Run(mailbox, THURSDAY + days(8) + 9h, THURSDAY + days(8) + 21h, {THURSDAY + days(8), THURSDAY + days(3000)});
    CHECK(mailbox.Mails().size() == before + 2);
}

static void Turned_off_there_are_no_messages_but_the_colours() {
    Mailbox mailbox;
    for (int day = 0; day < 7; day++) {
        Run(mailbox, FRIDAY + days(day), FRIDAY + days(day) + 23h, Days(FRIDAY, day + 1), false);
    }
    CHECK(mailbox.Mails().empty() && mailbox.ColoursUnlocked());

    // Turned on again, nothing comes late
    Run(mailbox, FRIDAY + days(6) + 23h, FRIDAY + days(7), Days(FRIDAY, 7));
    CHECK(mailbox.Mails().empty());
    mailbox.Update(FRIDAY + days(7) + 9h, Days(FRIDAY, 8), true, BEDTIME);
    CHECK(Kinds(mailbox) == "d");
}

static void The_newest_10_are_kept() {
    Mailbox mailbox;
    Run(mailbox, FRIDAY + 12h, FRIDAY + days(13) + 12h);  // Bedtimes, and two Thursdays
    CHECK(mailbox.Mails().size() == 10 && MOST_MAILS == 10);
    CHECK(Kinds(mailbox) == "bbtbbbbbbb");
    CHECK(mailbox.Unread() == 10);
    CHECK(mailbox.MarkRead() && mailbox.Unread() == 0 && !mailbox.MarkRead());
    for (size_t i = 1; i < mailbox.Mails().size(); i++) {
        CHECK(mailbox.Mails()[i].id == mailbox.Mails()[i - 1].id + 1);
    }
}

static void Everything_is_saved_and_loaded() {
    Mailbox mailbox;
    Run(mailbox, THURSDAY + 15h, THURSDAY + 21h, Days(THURSDAY - days(6), 7), true, 20 * 60 + 5);
    CHECK(Kinds(mailbox) == "Ctb");
    mailbox.MarkRead();
    mailbox.Update(THURSDAY + days(1) + 9h, Days(THURSDAY - days(6), 8), true, BEDTIME);
    const std::string saved = mailbox.Format();
    const std::string day = std::to_string(THURSDAY.time_since_epoch().count());
    const std::string next = std::to_string((THURSDAY + days(1)).time_since_epoch().count());
    CHECK(saved == "mailbox 1\nunlocked\nday todo " + next + "\nday seven " + day + "\nday bedtime " + day +
                       "\nday thursday " + day +
                       "\nmail read colours\nmail read thursday\nmail read bedtime 1205\nmail new todo\n");

    Mailbox loaded;
    CHECK(loaded.Parse(saved) && loaded.Format() == saved);
    CHECK(loaded.ColoursUnlocked() && loaded.Unread() == 1 && loaded.Mails()[2].minute == 1205);
    // What came before the restart does not come again
    Run(loaded, THURSDAY + 15h, THURSDAY + days(1) + 9h, Days(THURSDAY - days(6), 8));
    CHECK(Kinds(loaded) == "Ctbd");
    // And the next 7 days count from the last ones
    loaded.Update(THURSDAY + days(6) + 9h, Days(THURSDAY - days(6), 13), true, BEDTIME);
    loaded.Update(THURSDAY + days(7) + 9h, Days(THURSDAY - days(6), 14), true, BEDTIME);
    CHECK(Kinds(loaded) == "CtbddS");

    // Lines that make no sense are left out, and a file that is something else changes nothing
    CHECK(!loaded.Parse("") && !loaded.Parse("mailbox 2\n") && !loaded.Parse("todo 1\n") && Kinds(loaded) == "CtbddS");
    CHECK(loaded.Parse("mailbox 1\n\nday\nday todo x\nday other 5\nmail\nmail new\nmail new poem\nmail new bedtime\n"
                       "mail new bedtime 1440\nmail new bedtime -1\nmail new bedtime 7 8\nmail new bedtime 7"));
    CHECK(Kinds(loaded) == "b" && !loaded.ColoursUnlocked() && loaded.Format() == "mailbox 1\nmail new bedtime 7\n");
}

static void The_texts_are_those_of_the_design() {
    const auto text = [](MailKind kind, int minute = 0, bool hour_24 = false) {
        return Mailbox_Text({1, kind, minute, true}, hour_24);
    };
    CHECK(text(MailKind::TODO_DONE) == "You did your whole to-do list today. Great job! :D");
    CHECK(text(MailKind::COLOURS) ==
          "You did your whole to-do list 7 days in a row! Now you can change my colours. Great job. :D");
    CHECK(text(MailKind::SEVEN_AGAIN) == "You did your whole to-do list 7 days in a row, again! Great job. :D");
    CHECK(text(MailKind::THURSDAY) == "Hello, you are almost at Friday. Keep up the good work. :0");
    CHECK(text(MailKind::BEDTIME, BEDTIME) ==
          "It is 8:30. You should get ready, so you can have a productive day tomorrow. :)");
    CHECK(text(MailKind::BEDTIME, BEDTIME, true).starts_with("It is 20:30. "));
    CHECK(text(MailKind::BEDTIME, 5).starts_with("It is 12:05. "));
    CHECK(text(MailKind::BEDTIME, 5, true).starts_with("It is 0:05. "));
    CHECK(text(MailKind::BEDTIME, 12 * 60).starts_with("It is 12:00. "));
}

// ---- The service ----

static EventInbox s_news("Test", {EVENT_MAILBOX});

static int News() {
    int count = 0;
    Event event;
    while (s_news.Receive(&event, 0)) {
        count++;
    }
    return count;
}

static void Settle() { std::this_thread::sleep_for(150ms); }

static void Set_Time(sys_seconds local) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_local = local;
    }
    Event event = {EVENT_CLOCK_CHANGE, {}};  // As the clock service does every minute
    Events_Publish(event);
    Settle();
}

static void Finish(const std::vector<sys_days>& finished) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_finished = finished;
    }
    Events_Publish({EVENT_TODO, {}});
    Settle();
}

static std::string Saved() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_file;
}

static void The_service_leaves_messages_and_saves_them() {
    CHECK(Mailbox_Start());
    Settle();
    CHECK(News() == 1 && Mailbox_Get().empty() && Mailbox_Unread() == 0 && !Mailbox_ColoursUnlocked());
    CHECK(Mailbox_TodoStreak() == 0);

    // While the time is unknown
    Finish(Days(THURSDAY - days(6), 6));
    CHECK(Mailbox_Get().empty() && s_saves == 0 && Mailbox_TodoStreak() == 6);

    Set_Time(THURSDAY + 15h + 59min);
    CHECK(Mailbox_TodoStreak() == 6 && News() == 0);
    Finish(Days(THURSDAY - days(6), 7));
    CHECK(News() == 1 && Mailbox_ColoursUnlocked() && Mailbox_TodoStreak() == 7 && Mailbox_Unread() == 1);
    Set_Time(THURSDAY + 16h);
    SETTING_BEDTIME.Set(17 * 60 + 5);
    Set_Time(THURSDAY + 17h + 4min);
    Set_Time(THURSDAY + 17h + 5min);
    std::vector<MailboxItem> items = Mailbox_Get();  // The newest first
    CHECK(items.size() == 3 && Mailbox_Unread() == 3 && News() == 2);
    if (items.size() == 3) {
        CHECK(items[0].text.starts_with("It is 5:05.") && items[0].unread && !items[0].colours);
        CHECK(items[1].text.starts_with("Hello") && !items[1].colours);
        CHECK(items[2].text.find("7 days in a row!") != std::string::npos && items[2].colours);
    }
    SETTING_HOUR_24.Set(true);
    CHECK(Mailbox_Get()[0].text.starts_with("It is 17:05."));
    CHECK(Saved().ends_with("mail new colours\nmail new thursday\nmail new bedtime 1025\n"));

    Mailbox_MarkRead();
    CHECK(Mailbox_Unread() == 0 && !Mailbox_Get()[0].unread);
    Settle();
    CHECK(News() == 1 && Saved().ends_with("mail read colours\nmail read thursday\nmail read bedtime 1025\n"));
    const int saves = s_saves;
    Mailbox_MarkRead();  // Nothing is new, so nothing is written
    Set_Time(THURSDAY + 17h + 6min);
    CHECK(News() == 0 && s_saves == saves);

    // Turned off
    SETTING_MESSAGES.Set(false);
    Finish(Days(THURSDAY - days(6), 8));
    Set_Time(THURSDAY + days(1) + 17h + 4min);
    Set_Time(THURSDAY + days(1) + 17h + 5min);
    CHECK(Mailbox_Get().size() == 3 && Mailbox_Unread() == 0);
    SETTING_MESSAGES.Set(true);
    Set_Time(THURSDAY + days(1) + 17h + 6min);
    CHECK(Mailbox_Get().size() == 3);

    // A save that fails is not tried over and over
    s_save_fails = true;
    const int before = s_saves;
    Finish(Days(THURSDAY - days(6), 9));
    Set_Time(THURSDAY + days(2) + 9h);
    Set_Time(THURSDAY + days(2) + 9h + 1min);
    CHECK(Mailbox_Get().size() == 4 && s_saves == before + 1);
}

static void A_restart_repeats_nothing() {
    const std::string day = std::to_string(THURSDAY.time_since_epoch().count());
    s_file = "mailbox 1\nunlocked\nday todo " + day + "\nday seven " + day + "\nmail new colours\n";
    s_has_file = true;
    s_local = THURSDAY + 20h + 40min;  // Off at bedtime
    s_finished = Days(THURSDAY - days(6), 7);
    CHECK(Mailbox_Start());
    Settle();
    CHECK(Mailbox_Get().size() == 1 && Mailbox_Unread() == 1 && Mailbox_ColoursUnlocked() && s_saves == 0);
}

static void Messages_that_cannot_be_read_are_left_alone() {
    s_file = "mailbox 9\nSomething from newer firmware\n";
    s_has_file = true;
    s_local = THURSDAY + 9h;
    s_finished = Days(THURSDAY - days(6), 7);
    CHECK(Mailbox_Start());
    Settle();
    CHECK(Mailbox_Get().size() == 1 && Mailbox_ColoursUnlocked() && s_saves == 0);
}

int main(int argc, char** argv) {
    g_started = true;  // See refusing_mutex.h
    setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string run = argc > 1 ? argv[1] : "";
    if (run == "restart") {
        A_restart_repeats_nothing();
    } else if (run == "unreadable") {
        Messages_that_cannot_be_read_are_left_alone();
    } else {
        Days_in_a_row_are_counted();
        A_finished_list_is_praised_once_a_day();
        Seven_days_in_a_row_unlock_the_colours();
        The_praise_goes_on_for_years();
        The_colours_are_unlocked_by_the_past_too();
        Bedtime_comes_every_day();
        Thursday_afternoon_comes_once_a_week();
        What_passed_unseen_is_left_out();
        Going_back_in_time_repeats_nothing();
        Turned_off_there_are_no_messages_but_the_colours();
        The_newest_10_are_kept();
        Everything_is_saved_and_loaded();
        The_texts_are_those_of_the_design();
        The_service_leaves_messages_and_saves_them();
    }
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The mailbox task never ends
}
