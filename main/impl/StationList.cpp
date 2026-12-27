// See StationList.h. Runs on the UI task, so nothing here may wait.
#include "StationList.h"

#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

#include "Messages.h"
#include "PsramAllocator.h"
#include "RadioService.h"
#include "ui.h"  // LVGL UI (main/ui)

static_assert(UI_STATIONS_MAX == MOST_RADIO_STATIONS && UI_STATION_NAME_LENGTH == LONGEST_STATION_NAME,
              "The screen must take the whole list");

// A RadioStation, but in PSRAM: all of them together are too much for the internal memory
struct Shown {
    PsramString name;
    PsramString url;
};

static PsramVector<Shown> s_shown;  // What the numbers from the screen mean, also after the radio's list changed
static uint32_t s_question = 0;     // The open one about removing a station. 0 if there is none
static RadioStation s_remove;       // That station

static bool Is_Same(const Shown& shown, const RadioStation& station) {
    return std::string_view(shown.name) == station.name && std::string_view(shown.url) == station.url;
}

void StationList_Show() {
    if (!ui_is_open(&ui_RadioStationsScreen)) {
        PsramVector<Shown>().swap(s_shown);
        return;
    }
    Event event;
    if (!Events_Latest(EVENT_RADIO, &event)) {
        return;  // The list is not loaded yet
    }
    s_shown.clear();
    Radio_EachStation([](const RadioStation& station) {
        s_shown.push_back({PsramString(station.name.data(), station.name.size()),
                           PsramString(station.url.data(), station.url.size())});
    });
    PsramVector<const char*> names;
    names.reserve(s_shown.size());
    for (const Shown& station : s_shown) {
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
    std::optional<size_t> found;
    size_t place = 0;
    Radio_EachStation([&](const RadioStation& present) {
        if (!found && Is_Same(s_shown[station], present)) {
            found = place;
        }
        place++;
    });
    if (!found) {
        return false;
    }
    Radio_Play(*found);
    return true;
}

void ui_event_radio_remove(int station) {
    if (station < 0 || static_cast<size_t>(station) >= s_shown.size()) {
        return;
    }
    const Shown& shown = s_shown[station];
    s_remove = {std::string(shown.name.data(), shown.name.size()), std::string(shown.url.data(), shown.url.size())};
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
