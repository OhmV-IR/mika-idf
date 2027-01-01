#include "RadioService.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>

#include "AudioFile.h"
#include "AudioService.h"
#include "Messages.h"
#include "PlayerService.h"
#include "RadioLogic.h"
#include "Services.h"
#include "Storage.h"

static constexpr char STATIONS_FILE[] = "radio.txt";
static constexpr uint32_t UPDATE_MS = 200;
// After a test, so that the radio does not start and stop between the tests of several addresses
static constexpr std::chrono::seconds RESUME_AFTER(3);

using Time = std::chrono::steady_clock::time_point;

namespace {
// The stream as the radio plays it, but none of it reaches the speaker
class SilentStream final : public AudioSource {
    public:
        bool Start() override { return AudioFile_Stream().Start(); }
        void Stop() override { AudioFile_Stream().Stop(); }
        uint32_t SampleRate() override { return 0; }
        size_t Read(int32_t*, size_t) override { return 0; }
        bool Finished() override { return false; }
};

struct Test {
    uint32_t number = 0;  // Of the last one
    RadioTest result = RADIO_TEST_INTERRUPTED;
    std::string url;
    uint32_t attempt = 0;  // Of the stream
    Time deadline = {};
};
}  // namespace

static SilentStream s_silent;

// Wakes the task at once when the Wi-Fi changes, or for the button
static EventInbox s_inbox("Radio", {EVENT_WIFI,
#if !CONFIG_MIKA_MUSIC
                                    EVENT_BUTTON,
#endif
                                   });

// Held while using anything below, also while asking for sound, so that the newest request wins
static std::mutex s_mutex;
static std::vector<RadioStation> s_stations;  // Empty until loaded, so that nothing happens before
static bool s_loaded = false;
static bool s_can_save = false;  // Loaded, and there is no saved list that could not be read
static RadioLogic s_logic;
static uint32_t s_attempt = 0;  // The number of the last connection that was asked for
static RadioStatus s_status = {};
static Test s_test;
static std::vector<std::string> s_tested;  // The addresses that played, the newest last
static bool s_resume = false;  // The radio played before the test, and goes on after it
static Time s_resume_at = {};
static std::vector<RadioStation> s_to_remove;  // The radio task does it, within UPDATE_MS

bool Radio_HasWifi() {
    Event event;
    if (!Events_Latest(EVENT_WIFI, &event)) {
        return false;
    }
    // Without internet according to the Wi-Fi service, a station may still work, such as one in the same network
    return event.wifi.state == WIFI_CONNECTED ||
           (event.wifi.state == WIFI_FAILED && event.wifi.failure == WIFI_NO_INTERNET);
}

// ---- Call these with s_mutex held ----

// Publishes the status if something changed, and always after the list changed
static void Publish(const std::string& sent_name, const std::string& title, bool list_changed = false) {
    const RadioState state = s_logic.State();
    const RadioFailure failure = state == RADIO_FAILED ? s_logic.Failure() : RadioFailure();
    static size_t published_station = 0;
    static bool published = false;
    if (!list_changed && published && state == s_status.state && failure == s_status.failure &&
        published_station == s_status.station && sent_name == s_status.sent_name && title == s_status.title) {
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

// Ends a test that runs, and the wait for the radio to go on after one
static void Cancel_Test() {
    if (s_test.result == RADIO_TEST_RUNNING) {
        s_test.result = RADIO_TEST_INTERRUPTED;
    }
    s_resume = false;
    Audio_StopIf(s_silent);
}

static bool Is_Playing() {
    const RadioState state = s_logic.State();
    return state == RADIO_CONNECTING || state == RADIO_PLAYING;
}

static void Play(size_t station) {
    Cancel_Test();
    s_status.station = station;
    s_status.name = s_stations[station].name;
    const bool wifi = Radio_HasWifi();
    s_logic.Start(wifi, std::chrono::steady_clock::now());
    s_attempt = Choose(wifi);
    Audio_Play(AudioFile_Stream());
    Publish("", "");
}

// Where the station that was chosen is in the new list, or its end if it was removed. A station has nothing but its name
// and address, so one that had both changed is only known by all the others being where they were.
static std::vector<RadioStation>::const_iterator Find_Chosen(const std::vector<RadioStation>& stations) {
    const size_t at = s_status.station;
    if (at >= s_stations.size()) {
        return stations.end();
    }
    const RadioStation& chosen = s_stations[at];
    if (stations.size() == s_stations.size() &&
        std::equal(s_stations.begin(), s_stations.begin() + at, stations.begin()) &&
        std::equal(s_stations.begin() + at + 1, s_stations.end(), stations.begin() + at + 1)) {
        return stations.begin() + at;  // Unchanged, or changed in place
    }
    const auto found = std::find(stations.begin(), stations.end(), chosen);
    if (found != stations.end()) {
        return found;
    }
    // Renamed while the list changed in other ways too
    return std::find_if(stations.begin(), stations.end(),
                        [&](const RadioStation& station) { return station.url == chosen.url; });
}

// Takes the new list, and keeps the station that was chosen if it is still in it
static void Replace(const std::vector<RadioStation>& stations) {
    const auto found = Find_Chosen(stations);
    const std::string url = s_status.station < s_stations.size() ? s_stations[s_status.station].url : "";
    const bool kept = found != stations.end();
    const size_t station = kept ? static_cast<size_t>(found - stations.begin())
                                : std::min(s_status.station, stations.empty() ? 0 : stations.size() - 1);
    s_stations = stations;
    s_status.station = station;
    s_status.name = s_stations.empty() ? "" : s_stations[station].name;
    if (kept) {
        if (Is_Playing() && s_stations[station].url != url) {
            Play(station);
        }
        Publish(s_status.sent_name, s_status.title, true);
        return;
    }
    s_logic.Stop();
    Audio_StopIf(AudioFile_Stream());
    s_resume = false;
    if (s_test.result != RADIO_TEST_RUNNING) {
        Audio_StopIf(s_silent);
    }
    Publish("", "", true);
}

// ---- Saving ----

static std::mutex s_save_mutex;  // One save at a time
static std::mutex s_done_mutex;  // Held while using the ones below
static std::condition_variable s_done_wake;
static std::string s_save_contents;
static bool s_save_done = false;
static bool s_save_stored = false;

static void Save_Run() {
    const bool stored = Storage_Save(STATIONS_FILE, s_save_contents);
    std::lock_guard<std::mutex> lock(s_done_mutex);
    s_save_stored = stored;
    s_save_done = true;
    s_done_wake.notify_one();
}

// In a task of its own, because saving writes to flash and needs more stack than a caller may have, see Storage.h
static bool Store(const std::string& contents) {
    std::unique_lock<std::mutex> lock(s_done_mutex);
    s_save_contents = contents;
    s_save_done = false;
    if (!Service_StartTaskInPsram("Radio save", Save_Run, 8192)) {
        return false;
    }
    s_done_wake.wait(lock, [] { return s_save_done; });
    return s_save_stored;
}

// ---- For other tasks ----

std::vector<RadioStation> Radio_Stations() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_stations;
}

void Radio_EachStation(const std::function<void(const RadioStation&)>& read) {
    std::lock_guard<std::mutex> lock(s_mutex);
    for (const RadioStation& station : s_stations) {
        read(station);
    }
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
    if (!s_loaded) {
        return;
    }
    Cancel_Test();
    s_logic.Stop();
    Audio_StopIf(AudioFile_Stream());
    Publish("", "");
}

RadioStatus Radio_Status() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_status;
}

uint32_t Radio_Test(const std::string& url) {
    std::lock_guard<std::mutex> lock(s_mutex);
    // The radio still has the speaker, or an earlier test has it and the radio waits to go on
    const bool resume = (Is_Playing() && Audio_IsCurrent(AudioFile_Stream())) || (s_resume && Audio_IsCurrent(s_silent));
    const uint32_t number = s_test.number + 1;
    if (!s_loaded || !Radio_HasWifi()) {
        s_test = {number, s_loaded ? RADIO_TEST_NO_WIFI : RADIO_TEST_NOT_READY, url};
        s_resume = false;
        Audio_StopIf(s_silent);
        return number;
    }
    s_logic.Stop();
    s_resume = resume;
    s_test = {number, RADIO_TEST_RUNNING, url, AudioFile_ChooseStream(url.c_str()),
              std::chrono::steady_clock::now() + RadioLogic::ATTEMPT_TIME};
    Audio_Play(s_silent);
    Publish("", "");
    return number;
}

RadioTest Radio_TestResult(uint32_t test) {
    std::lock_guard<std::mutex> lock(s_mutex);
    return test == s_test.number ? s_test.result : RADIO_TEST_INTERRUPTED;
}

// Call with s_save_mutex held
static RadioSave Save(const std::vector<RadioStation>& stations) {
    if (stations.size() > MOST_RADIO_STATIONS ||
        std::any_of(stations.begin(), stations.end(),
                    [](const RadioStation& station) { return RadioStations_Problem(station) != nullptr; })) {
        return RADIO_SAVE_INVALID;
    }
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (!s_can_save) {
            return RADIO_SAVE_FAILED;
        }
        for (const RadioStation& station : stations) {
            const bool saved = std::any_of(s_stations.begin(), s_stations.end(),
                                           [&](const RadioStation& old) { return old.url == station.url; });
            if (!saved && std::find(s_tested.begin(), s_tested.end(), station.url) == s_tested.end()) {
                return RADIO_SAVE_UNTESTED;
            }
        }
    }
    // Without s_mutex, so that the radio goes on meanwhile
    if (!Store(RadioStations_Format(stations))) {
        return RADIO_SAVE_FAILED;
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    Replace(stations);
    return RADIO_SAVED;
}

RadioSave Radio_SaveStations(const std::vector<RadioStation>& stations) {
    const std::lock_guard<std::mutex> one_at_a_time(s_save_mutex);
    return Save(stations);
}

void Radio_RemoveStation(const RadioStation& station) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_to_remove.push_back(station);
}

// ---- The radio task ----

static void Remove_Stations() {
    std::vector<RadioStation> to_remove;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        to_remove.swap(s_to_remove);
    }
    for (const RadioStation& station : to_remove) {
        const std::lock_guard<std::mutex> one_at_a_time(s_save_mutex);  // So that no other change comes between
        std::vector<RadioStation> stations = Radio_Stations();
        const auto found = std::find(stations.begin(), stations.end(), station);
        if (found == stations.end()) {
            continue;
        }
        stations.erase(found);
        if (Save(stations) != RADIO_SAVED) {
            Message_Show("Not removed", ("I cannot save the list, so " + station.name + " stays. Try again.").c_str());
        }
    }
}

// Call with s_mutex held
static void Update_Test() {
    const Time now = std::chrono::steady_clock::now();
    if (s_test.result != RADIO_TEST_RUNNING) {
        if (s_resume && now >= s_resume_at) {
            if (Audio_IsCurrent(s_silent)) {
                Play(s_status.station);
            }
            s_resume = false;
        }
        return;
    }
    if (!Audio_IsCurrent(s_silent)) {  // Something else was played, or the sound was stopped
        s_test.result = RADIO_TEST_INTERRUPTED;
        s_resume = false;
        return;
    }
    const StreamStatus stream = AudioFile_StreamStatus();
    const bool opened = stream.attempt == s_test.attempt;
    if (opened && stream.received > 0) {
        s_test.result = RADIO_TEST_PLAYS;
        std::erase(s_tested, s_test.url);
        s_tested.push_back(s_test.url);
        if (s_tested.size() > MOST_RADIO_STATIONS) {
            s_tested.erase(s_tested.begin());
        }
    } else if ((opened && stream.state == STREAM_ENDED) || now >= s_test.deadline) {
        s_test.result = Radio_HasWifi() ? RADIO_TEST_NO_SOUND : RADIO_TEST_NO_WIFI;
    } else {
        return;
    }
    printf("Radio: the address %s\n", s_test.result == RADIO_TEST_PLAYS ? "plays" : "cannot be played");
    if (s_resume) {
        s_resume_at = now + RESUME_AFTER;
    } else {
        Audio_StopIf(s_silent);
    }
}

static void Update() {
    std::lock_guard<std::mutex> lock(s_mutex);
    Update_Test();
    const RadioState state = s_logic.State();
    if (state == RADIO_STOPPED || state == RADIO_FAILED) {
        return;
    }
    if (!Audio_IsCurrent(AudioFile_Stream())) {  // Something else was played, or the sound was stopped
        s_logic.Stop();
        Publish("", "");
        return;
    }

    const bool wifi = Radio_HasWifi();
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
        [[maybe_unused]] const bool received = s_inbox.Receive(&event, UPDATE_MS);
#if !CONFIG_MIKA_MUSIC  // Otherwise the player does it, which knows whether to go on with the music or the radio
        if (received && event.type == EVENT_BUTTON && event.button.kind == PRESS_DOUBLE && !event.button.ringing) {
            Player_ToggleAll();
        }
#endif
        Remove_Stations();
        Update();
    }
}

// The saved list. A device that has none saves the built-in one, which the user can then change
static std::vector<RadioStation> Load_Stations(bool* can_save) {
    std::string contents;
    const StorageLoadResult result = Storage_Load(STATIONS_FILE, &contents);
    *can_save = result != STORAGE_ERROR;  // Otherwise a change would replace a list that may still be there
    if (result == STORAGE_LOADED) {
        std::vector<RadioStation> stations = RadioStations_Parse(contents);
        if (!stations.empty() || contents.empty()) {  // Empty if the user removed them all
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
    bool can_save = false;
    std::vector<RadioStation> stations = Load_Stations(&can_save);
    std::lock_guard<std::mutex> lock(s_mutex);
    s_stations.swap(stations);
    s_loaded = true;
    s_can_save = can_save;
    s_status.name = s_stations.empty() ? "" : s_stations[0].name;
    Publish("", "", true);
}

bool Radio_Start() {
    return Service_StartTaskInPsram("Radio", Radio_Run) && Service_StartTaskInPsram("Radio list", Load, 8192);
}
