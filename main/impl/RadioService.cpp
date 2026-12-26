#include "RadioService.h"

#include <chrono>
#include <cstdio>
#include <mutex>

#include "AudioFile.h"
#include "AudioService.h"
#include "Messages.h"
#include "RadioLogic.h"
#include "Services.h"
#include "Storage.h"

static constexpr char STATIONS_FILE[] = "radio.txt";
static constexpr uint32_t UPDATE_MS = 200;

// Wakes the task at once when the Wi-Fi changes
static EventInbox s_inbox("Radio", {EVENT_WIFI});

// Held while using anything below, also while asking for sound, so that the newest request wins
static std::mutex s_mutex;
static std::vector<RadioStation> s_stations;  // Empty until loaded, so that nothing happens before
static RadioLogic s_logic;
static uint32_t s_attempt = 0;  // The number of the last connection that was asked for
static RadioStatus s_status = {};

static bool Has_Wifi() {
    Event event;
    if (!Events_Latest(EVENT_WIFI, &event)) {
        return false;
    }
    // Without internet according to the Wi-Fi service, a station may still work, such as one in the same network
    return event.wifi.state == WIFI_CONNECTED ||
           (event.wifi.state == WIFI_FAILED && event.wifi.failure == WIFI_NO_INTERNET);
}

// ---- Call these with s_mutex held ----

// Publishes the status if something changed
static void Publish(const std::string& sent_name, const std::string& title) {
    const RadioState state = s_logic.State();
    const RadioFailure failure = state == RADIO_FAILED ? s_logic.Failure() : RadioFailure();
    static size_t published_station = 0;
    static bool published = false;
    if (published && state == s_status.state && failure == s_status.failure && published_station == s_status.station &&
        sent_name == s_status.sent_name && title == s_status.title) {
        return;
    }
    if (title != s_status.title && !title.empty()) {
        printf("Radio: now playing %s\n", title.c_str());
    }
    if (!published || state != s_status.state || published_station != s_status.station) {
        static const char* const STATES[] = {"stopped", "connecting to", "playing", "failed:"};
        printf("Radio: %s %s\n", STATES[state], s_status.name.c_str());
    }
    published = true;
    published_station = s_status.station;
    s_status.state = state;
    s_status.failure = failure;
    s_status.sent_name = sent_name;
    s_status.title = title;
    Event event = {EVENT_RADIO, {}};
    event.radio = {state, failure, static_cast<uint8_t>(s_status.station)};
    Events_Publish(event);
}

// Returns the number of the attempt
static uint32_t Choose(bool wifi) {
    // Without Wi-Fi there is no network to use at all, so no address
    return AudioFile_ChooseStream(wifi ? s_stations[s_status.station].url.c_str() : "");
}

static void Play(size_t station) {
    s_status.station = station;
    s_status.name = s_stations[station].name;
    const bool wifi = Has_Wifi();
    s_logic.Start(wifi, std::chrono::steady_clock::now());
    s_attempt = Choose(wifi);
    Audio_Play(AudioFile_Stream());
    Publish("", "");
}

// ---- For other tasks ----

std::vector<RadioStation> Radio_Stations() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_stations;
}

void Radio_Play(size_t station) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (station < s_stations.size()) {
        Play(station);
    }
}

void Radio_Next() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_stations.empty()) {
        Play((s_status.station + 1) % s_stations.size());
    }
}

void Radio_Previous() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_stations.empty()) {
        Play((s_status.station + s_stations.size() - 1) % s_stations.size());
    }
}

void Radio_Stop() {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_stations.empty()) {
        return;
    }
    s_logic.Stop();
    Audio_StopIf(AudioFile_Stream());
    Publish("", "");
}

RadioStatus Radio_Status() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_status;
}

// ---- The radio task ----

static void Update() {
    std::lock_guard<std::mutex> lock(s_mutex);
    const RadioState state = s_logic.State();
    if (state == RADIO_STOPPED || state == RADIO_FAILED) {
        return;
    }
    if (!Audio_IsCurrent(AudioFile_Stream())) {  // Something else was played, or the sound was stopped
        s_logic.Stop();
        Publish("", "");
        return;
    }

    const bool wifi = Has_Wifi();
    const StreamStatus stream = AudioFile_StreamStatus();
    const bool opened = stream.attempt == s_attempt;
    std::string sent_name = s_status.sent_name;
    std::string title = s_status.title;
    if (opened && !stream.station.empty()) {
        sent_name = stream.station;
    }
    if (opened && !stream.title.empty()) {
        title = stream.title;
    }

    const RadioLogic::Input input = {wifi, opened, stream.state == STREAM_ENDED, stream.received};
    switch (s_logic.Update(input, std::chrono::steady_clock::now())) {
        case RadioLogic::CONNECT:
            printf("Radio: connecting again\n");
            s_attempt = Choose(true);
            if (!Audio_PlayAgain(AudioFile_Stream())) {
                s_logic.Stop();
            }
            break;
        case RadioLogic::GIVE_UP: {
            Audio_StopIf(AudioFile_Stream());
            const std::string text = s_logic.Failure() == RADIO_NO_WIFI
                                         ? "There is no Wi-Fi. Connect to a network, then play the station again."
                                         : "Cannot play " + s_status.name + ". Try again later.";
            Message_Show("Radio stopped", text.c_str());
            break;
        }
        case RadioLogic::NOTHING:
            break;
    }
    if (s_logic.State() == RADIO_STOPPED || s_logic.State() == RADIO_FAILED) {
        sent_name.clear();
        title.clear();
    }
    Publish(sent_name, title);
}

static void Radio_Run() {
    while (true) {
        Event event;
        s_inbox.Receive(&event, UPDATE_MS);
        Update();
    }
}

// The saved list. A device that has none saves the built-in one, which the user can then change
static std::vector<RadioStation> Load_Stations() {
    std::string contents;
    const StorageLoadResult result = Storage_Load(STATIONS_FILE, &contents);
    if (result == STORAGE_LOADED) {
        std::vector<RadioStation> stations = RadioStations_Parse(contents);
        if (!stations.empty()) {
            return stations;
        }
    }
    std::vector<RadioStation> stations = RadioStations_Builtin();
    if (result == STORAGE_NO_FILE && !Storage_Save(STATIONS_FILE, RadioStations_Format(stations))) {
        printf("Radio: the station list could not be saved\n");
    }
    return stations;
}

// Runs once, in a task that ends afterwards: saving needs more stack than the radio task or the startup task has
static void Load() {
    std::vector<RadioStation> stations = Load_Stations();
    std::lock_guard<std::mutex> lock(s_mutex);
    s_stations.swap(stations);
    s_status.name = s_stations[0].name;
    Publish("", "");
}

bool Radio_Start() {
    return Service_StartTask("Radio", Radio_Run) && Service_StartTask("Radio list", Load, 8192);
}
