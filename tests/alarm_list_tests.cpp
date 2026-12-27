// Tests what AlarmListScreen shows and asks for, with a pretend alarm service, clock, messages and screen. See
// CMakeLists.txt for how to run them.
#include "AlarmList.h"
#include "AlarmService.h"
#include "ClockService.h"
#include "Messages.h"
#include "ui.h"

#include <cstdio>
#include <string>
#include <vector>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- The pretend services ----

static std::vector<Alarm> s_alarms;
static AlarmResult s_result = ALARM_OK;
static std::string s_asked;  // What was asked of the alarm service last
static int s_listings;
static int s_seconds = -1;   // Until the next one. -1 for none
static bool s_clock_known = true;

std::vector<Alarm> Alarm_List() {
    s_listings++;
    return s_alarms;
}
AlarmResult Alarm_Add(int hour, int minute, uint8_t days) {
    s_asked = "add " + std::to_string(hour) + ":" + std::to_string(minute) + " " + std::to_string(days);
    return s_result;
}
AlarmResult Alarm_Change(uint32_t id, int hour, int minute, uint8_t days) {
    s_asked = "change " + std::to_string(id) + " " + std::to_string(hour) + ":" + std::to_string(minute) + " " +
              std::to_string(days);
    return s_result;
}
AlarmResult Alarm_Turn(uint32_t id, bool on) {
    s_asked = "turn " + std::to_string(id) + (on ? " on" : " off");
    return s_result;
}
AlarmResult Alarm_Delete(uint32_t id) {
    s_asked = "delete " + std::to_string(id);
    return s_result;
}
bool Alarm_Next(uint32_t* seconds) {
    if (s_seconds >= 0) {
        *seconds = static_cast<uint32_t>(s_seconds);
    }
    return s_seconds >= 0;
}
std::string Alarm_TimeText(int hour, int minute) { return std::to_string(hour) + "h" + std::to_string(minute); }
bool Clock_Now(time_t*) { return s_clock_known; }

static std::string s_message;
static uint32_t s_question = 0;
void Message_Show(const char* title, const char* text, const char*) { s_message = std::string(title) + ": " + text; }
uint32_t Message_Ask(const char* title, const char* text, const char* confirm, const char*) {
    s_message = std::string(title) + ": " + text + " " + confirm;
    return ++s_question;
}

const ui_screen_t ui_AlarmListScreen = {"AlarmListScreen"};
static bool s_open = true;
static std::string s_shown;  // The numbers of the alarms, with - after those that are off
static int s_minutes;
static bool s_shown_known;
bool ui_is_open(const ui_screen_t* screen) { return screen == &ui_AlarmListScreen && s_open; }
void ui_AlarmListScreen_set(const ui_alarm_item_t* alarms, int count, bool clock_known, int next_minutes) {
    s_shown.clear();
    for (int i = 0; i < count; i++) {
        s_shown += std::to_string(alarms[i].id) + (alarms[i].on ? " " : "- ");
        CHECK(alarms[i].at.hour < 24 && alarms[i].at.days == alarms[i].id);  // The tests give each its number as days
    }
    s_shown_known = clock_known;
    s_minutes = next_minutes;
}

// ---- Tests ----

static void The_alarms_are_shown_by_the_time_of_day() {
    s_alarms = {{1, 22, 0, 1, true, false, false}, {2, 6, 30, 2, false, false, false}, {3, 6, 5, 3, true, false, false},
                {4, 6, 30, 4, true, false, false}};
    AlarmList_Show();
    CHECK(s_shown == "3 2- 4 1 " && s_shown_known && s_minutes == -1);

    s_clock_known = false;
    AlarmList_Show();
    CHECK(!s_shown_known);
    s_clock_known = true;

    s_open = false;
    s_listings = 0;
    AlarmList_Show();
    CHECK(s_listings == 0);
    s_open = true;
}

static void The_countdown_is_in_minutes_as_people_count() {
    static const int CASES[][2] = {{0, 1}, {1, 1}, {60, 1}, {61, 2}, {26370, 440}, {26400, 440}, {7 * 86400, 10080}};
    for (const auto& [seconds, minutes] : CASES) {
        s_seconds = seconds;
        AlarmList_Show();
        CHECK(s_minutes == minutes);
    }
    s_seconds = -1;
}

static void Changes_go_to_the_service_and_a_refusal_is_told() {
    ui_event_alarm_add(7, 5, 31);
    CHECK(s_asked == "add 7:5 31");
    ui_event_alarm_change(2, 23, 59, 0);
    CHECK(s_asked == "change 2 23:59 0");
    ui_event_alarm_turn(3, true);
    CHECK(s_asked == "turn 3 on");
    ui_event_alarm_turn(3, false);
    CHECK(s_asked == "turn 3 off");
    CHECK(s_message.empty());

    s_result = ALARM_NO_TIME;
    ui_event_alarm_turn(3, true);
    CHECK(s_message.rfind("Clock not set: ", 0) == 0);
    s_result = ALARM_FULL;
    ui_event_alarm_add(7, 5, 31);
    CHECK(s_message.rfind("List is full: ", 0) == 0);
    s_result = ALARM_UNAVAILABLE;
    ui_event_alarm_change(2, 7, 5, 31);
    CHECK(s_message.rfind("Alarm not changed: ", 0) == 0);
    s_result = ALARM_OK;
}

static void An_alarm_is_deleted_only_after_a_yes() {
    s_asked.clear();
    ui_event_alarm_delete(2);
    CHECK(s_message == "Delete alarm?: I will delete the 6h30 alarm. Delete" && s_asked.empty());
    AlarmList_Answer({s_question, false});
    AlarmList_Answer({s_question, true});  // Answered already
    CHECK(s_asked.empty());

    ui_event_alarm_delete(1);
    AlarmList_Answer({s_question + 1, true});  // Somebody else's question
    CHECK(s_asked.empty());
    AlarmList_Answer({s_question, true});
    CHECK(s_asked == "delete 1");

    s_message.clear();
    ui_event_alarm_delete(99);  // Gone meanwhile
    CHECK(s_message.empty());
}

int main() {
#define RUN(test) (printf("%s\n", #test), test())
    RUN(The_alarms_are_shown_by_the_time_of_day);
    RUN(The_countdown_is_in_minutes_as_people_count);
    RUN(Changes_go_to_the_service_and_a_refusal_is_told);
    RUN(An_alarm_is_deleted_only_after_a_yes);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
