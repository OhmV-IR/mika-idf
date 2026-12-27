// See StationList.h. Runs on the UI task, so nothing here may wait.
#include "StationList.h"

#include <algorithm>
#include <cstdio>
#include <vector>

#include "Messages.h"
#include "RadioService.h"
#include "ui.h"  // LVGL UI (main/ui)

static_assert(UI_STATIONS_MAX == MOST_RADIO_STATIONS && UI_STATION_NAME_LENGTH == LONGEST_STATION_NAME,
              "The screen must take the whole list");

static std::vector<RadioStation> s_shown;  // What the numbers from the screen mean, also after the radio's list changed
static uint32_t s_question = 0;            // The open one about removing a station. 0 if there is none
static RadioStation s_remove;              // That station

void StationList_Show() {
    if (!ui_is_open(&ui_RadioStationsScreen)) {
        std::vector<RadioStation>().swap(s_shown);
        return;
    }
    Event event;
    if (!Events_Latest(EVENT_RADIO, &event)) {
        return;  // The list is not loaded yet
    }
    s_shown = Radio_Stations();
    std::vector<const char*> names;
    names.reserve(s_shown.size());
    for (const RadioStation& station : s_shown) {
        names.push_back(station.name.c_str());
    }
    ui_RadioStationsScreen_set(names.data(), static_cast<int>(names.size()), Radio_HasWifi());

    const RadioStatus radio = Radio_Status();
    const bool connecting = radio.state == RADIO_CONNECTING;
    const bool on = connecting || radio.state == RADIO_PLAYING;
    ui_RadioStationsScreen_set_playing(on ? static_cast<int>(radio.station) : -1, connecting);
}

bool ui_event_radio_play(int station) {
    if (station < 0 || static_cast<size_t>(station) >= s_shown.size()) {
        return false;
    }
    const std::vector<RadioStation> stations = Radio_Stations();
    const auto found = std::find(stations.begin(), stations.end(), s_shown[station]);
    if (found == stations.end()) {
        return false;
    }
    Radio_Play(static_cast<size_t>(found - stations.begin()));
    return true;
}

void ui_event_radio_remove(int station) {
    if (station < 0 || static_cast<size_t>(station) >= s_shown.size()) {
        return;
    }
    s_remove = s_shown[station];
    char text[sizeof(Message::text)];
    snprintf(text, sizeof(text), "I will remove %s from your stations.", s_remove.name.c_str());
    s_question = Message_Ask("Remove station?", text, "Remove");
}

void StationList_Answer(const MessageAnswer& answer) {
    if (s_question == 0 || answer.question != s_question) {
        return;  // Somebody else's question
    }
    s_question = 0;
    if (answer.confirmed) {
        Radio_RemoveStation(s_remove);
    }
}
