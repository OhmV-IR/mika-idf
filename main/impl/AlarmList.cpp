#include "AlarmList.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "AlarmService.h"
#include "ClockService.h"
#include "Messages.h"

#include "ui.h"  // LVGL UI (main/ui)

static_assert(UI_ALARM_MAX == ALARM_MOST, "The screen must take the whole list");

// The open question about deleting an alarm. 0 if there is none
static uint32_t s_question = 0;
static uint32_t s_delete = 0;  // Its id

void AlarmList_Show() {
    if (!ui_is_open(&ui_AlarmListScreen)) {
        return;
    }
    std::vector<Alarm> alarms = Alarm_List();
    std::stable_sort(alarms.begin(), alarms.end(), [](const Alarm& a, const Alarm& b) {
        return a.hour * 60 + a.minute < b.hour * 60 + b.minute;
    });
    ui_alarm_item_t shown[UI_ALARM_MAX] = {};
    int count = 0;
    for (const Alarm& alarm : alarms) {
        shown[count++] = {alarm.id, {alarm.hour, alarm.minute, alarm.days}, alarm.on};
    }

    // Minutes that have begun count, so at 6:00:30 an alarm for 6:10 is in 10 minutes, as people count
    int minutes = -1;
    uint32_t seconds = 0;
    if (Alarm_Next(&seconds)) {
        minutes = std::max(1, static_cast<int>((seconds + 59) / 60));
    }
    time_t now = 0;
    ui_AlarmListScreen_set(shown, count, Clock_Now(&now), minutes);
}

static void Say_If_Refused(AlarmResult result) {
    switch (result) {
        case ALARM_OK:
            break;
        case ALARM_NO_TIME:
            Message_Show("Clock not set", "Alarms need to know the time. Set it in the clock settings.");
            break;
        case ALARM_FULL:
            ui_event_alarm_full();
            break;
        default:
            Message_Show("Alarm not changed", "Please try again.");
            break;
    }
}

void ui_event_alarm_add(int hour, int minute, uint8_t days) {
    Say_If_Refused(Alarm_Add(hour, minute, days));
}

void ui_event_alarm_change(uint32_t id, int hour, int minute, uint8_t days) {
    Say_If_Refused(Alarm_Change(id, hour, minute, days));
}

void ui_event_alarm_turn(uint32_t id, bool on) {
    Say_If_Refused(Alarm_Turn(id, on));
}

void ui_event_alarm_full(void) {
    Message_Show("List is full", "Hold an alarm to delete it, then add another.");
}

void ui_event_alarm_delete(uint32_t id) {
    for (const Alarm& alarm : Alarm_List()) {
        if (alarm.id == id) {
            const std::string text = "I will delete the " + Alarm_TimeText(alarm.hour, alarm.minute) + " alarm.";
            s_delete = id;
            s_question = Message_Ask("Delete alarm?", text.c_str(), "Delete");
        }
    }
}

void AlarmList_Answer(const MessageAnswer& answer) {
    if (s_question == 0 || answer.question != s_question) {
        return;
    }
    s_question = 0;
    if (answer.confirmed) {
        Alarm_Delete(s_delete);
    }
}
