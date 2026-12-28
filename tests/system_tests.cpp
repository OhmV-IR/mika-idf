// Tests for the factory reset and the storage sizes, with the real settings, messages and events, and pretend flash.
// See CMakeLists.txt for how to run them.
#include "AlarmService.h"
#include "Events.h"
#include "LibraryService.h"
#include "Messages.h"
#include "MoodService.h"
#include "PlayerService.h"
#include "RadioService.h"
#include "SD_Card.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "Storage.h"
#include "SystemService.h"
#include "TodoService.h"
#include "WifiDriver.h"
#include "WifiService.h"
#include "esp_system.h"
#include "ui_events.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace std::chrono_literals;

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- The device ----

// What another task does at one step of the reset. Called with the name of each step before and after it
static void (*s_meanwhile)(const std::string& step) = nullptr;
static void Meanwhile(const std::string& step) {
    if (s_meanwhile != nullptr) {
        s_meanwhile(step);
    }
}

static std::mutex s_mutex;
static std::map<std::string, int32_t> s_flash;  // Settings
static std::map<std::string, std::string> s_flash_texts;
static bool s_user_data = true;
static std::vector<std::string> s_done;  // What happened to flash, in order
static bool s_flash_works = true;        // For settings
static bool s_storage_works = true;
static int s_changes_during_erase;  // So many settings change while the user data is erased
static std::condition_variable s_restarted;
static int s_restarts;

static bool Do(const std::string& what, bool works) {
    Meanwhile("before " + what);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_done.push_back(what + (works ? "" : " failed"));
    }
    Meanwhile("after " + what);
    return works;
}

static uint32_t s_played_playlist, s_played_song = 1;
void Player_Play(uint32_t playlist, uint32_t song) {
    s_played_playlist = playlist;
    s_played_song = song;
}

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char* key, int32_t* value) {
    std::lock_guard<std::mutex> lock(s_mutex);
    auto found = s_flash.find(key);
    if (found == s_flash.end()) {
        return false;
    }
    *value = found->second;
    return true;
}
bool SettingsStore_Read(const char* key, std::string* value) {
    std::lock_guard<std::mutex> lock(s_mutex);
    auto found = s_flash_texts.find(key);
    if (found == s_flash_texts.end()) {
        return false;
    }
    *value = found->second;
    return true;
}
bool SettingsStore_Write(const char* key, int32_t value) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_flash_works) {
        s_flash[key] = value;
    }
    return s_flash_works;
}
bool SettingsStore_Write(const char* key, const std::string& value) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_flash_works) {
        s_flash_texts[key] = value;
    }
    return s_flash_works;
}
bool SettingsStore_Erase() {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_flash_works) {
            s_flash.clear();
            s_flash_texts.clear();
        }
    }
    return Do("settings", s_flash_works);
}

static bool s_flash_erase_works = true;
bool SettingsStore_EraseFlash() {
    return Do("flash", s_flash_erase_works);
}

IntSetting& Audio_VolumeSetting() { return SETTING_VOLUME; }

static bool s_bluetooth_works = true;
static int s_bluetooth_forgets = 0;
bool Bluetooth_ForgetAll() {
    s_bluetooth_forgets++;
    return s_bluetooth_works;
}

bool Storage_GetUsage(size_t* used, size_t* total) {
    *used = 36 * 1024;
    *total = 512 * 1024;
    return s_storage_works;
}
bool Storage_Erase() {
    for (int i = 0; i < s_changes_during_erase; i++) {
        SETTING_VOLUME.Set(90 + i);
    }
    const bool works = Do("user data", s_storage_works);
    if (works) {
        s_user_data = false;
    }
    return works;
}

static SD_Result s_card = SD_READY;
static std::atomic<bool> s_card_slow = false;
static std::atomic<int> s_card_reads = 0;
static std::atomic<bool> s_card_reading = false;
SD_Result SD_GetUsage(uint64_t* used, uint64_t* total) {
    s_card_reads++;
    s_card_reading = true;
    while (s_card_slow) {
        std::this_thread::sleep_for(1ms);
    }
    s_card_reading = false;
    if (s_card == SD_READY) {
        *used = 12ull << 30;
        *total = 1024ull << 30;
    }
    return s_card;
}

// Like the real one, it never returns. The next test goes on with the task that starts then
void esp_restart() {
    Meanwhile("before restart");
    Do("restart", true);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_restarts++;
    }
    s_restarted.notify_all();
    while (true) {
        std::this_thread::sleep_for(1h);
    }
}

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}

// ---- The radio ----
// The routers are Home, Work and Cafe, with passwords such as "Home-password". Joining stops before one of the steps until
// it is let go

enum Step { LINKED, ADDRESSED, CHECKED, NOWHERE };
struct Radio {
    std::mutex mutex;
    Step holds = NOWHERE;
    Step next = NOWHERE;  // What it holds back
    std::string network;  // That it is on, or joining
    uint32_t check = 0;
    int joins = 0;
};
static Radio s_radio;

static void Report(decltype(WifiWork::type) type, uint8_t detail = 0, uint32_t check = 0) {
    Event event = {EVENT_WIFI_WORK, {}};
    event.wifi_work = {type, detail, check};
    Events_Publish(event);
}

// Call it with the mutex held
static void Go_On(Step step) {
    if (s_radio.network.empty()) {
        return;
    }
    if (step == s_radio.holds) {
        s_radio.next = step;
        return;
    }
    switch (step) {
        case LINKED:
            Report(WifiWork::LINKED);
            Go_On(ADDRESSED);
            break;
        case ADDRESSED:
            Report(WifiWork::ADDRESSED);  // Then the service checks the internet
            break;
        default:
            Report(WifiWork::CHECKED, 1, s_radio.check);
            break;
    }
}

static void Let_Go() {
    std::lock_guard<std::mutex> lock(s_radio.mutex);
    s_radio.holds = NOWHERE;
    const Step next = s_radio.next;
    s_radio.next = NOWHERE;
    if (next != NOWHERE) {
        Go_On(next);
    }
}

bool WifiDriver_Start() { return true; }
bool WifiDriver_Scan() {
    Report(WifiWork::SCANNED, 1);
    return true;
}
void WifiDriver_StopScan() {}
std::vector<WifiFound> WifiDriver_TakeFound() {
    return {{"Home", -50, WIFI_PASSWORD}, {"Work", -60, WIFI_PASSWORD}, {"Cafe", -70, WIFI_PASSWORD}};
}
bool WifiDriver_Connect(const WifiNetwork& network) {
    std::lock_guard<std::mutex> lock(s_radio.mutex);
    s_radio.joins++;
    if (network.password != network.name + "-password") {
        Report(WifiWork::UNLINKED, 15);
        return true;
    }
    s_radio.network = network.name;
    Go_On(LINKED);
    return true;
}
void WifiDriver_Disconnect() {
    std::lock_guard<std::mutex> lock(s_radio.mutex);
    s_radio.network.clear();
    s_radio.next = NOWHERE;
    Report(WifiWork::UNLINKED, 8);
}
bool WifiDriver_StartHotspot(const WifiNetwork&, uint8_t) { return true; }
bool WifiDriver_StopHotspot() { return true; }
void WifiDriver_CheckInternet(uint32_t check) {
    std::lock_guard<std::mutex> lock(s_radio.mutex);
    s_radio.check = check;
    Go_On(CHECKED);
}

// ---- The user ----

static EventInbox s_ui("UI", {EVENT_MESSAGE, EVENT_STORAGE});

// Waits for the next message. Empty if none comes
static Message Wait_For_Message(std::chrono::milliseconds time = 2000ms) {
    Message message = {};
    const auto end = std::chrono::steady_clock::now() + time;
    while (!Messages_Next(&message) && std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(1ms);
    }
    return message;
}

static std::string Done() {
    std::lock_guard<std::mutex> lock(s_mutex);
    std::string all;
    for (const std::string& what : s_done) {
        all += (all.empty() ? "" : ", ") + what;
    }
    return all;
}

static bool Wait_For_Restart(int restarts) {
    std::unique_lock<std::mutex> lock(s_mutex);
    return s_restarted.wait_for(lock, 2s, [restarts] { return s_restarts == restarts; });
}

// A device in use. Its settings are in flash
static void Fill() {
    s_flash_works = s_storage_works = true;
    SETTING_VOLUME.Set(80);
    SETTING_BRIGHTNESS.Set(40);
    CHECK(Settings_Save());
    std::lock_guard<std::mutex> lock(s_mutex);
    CHECK(s_flash.size() >= 2);
    s_user_data = true;
    s_done.clear();
}

static bool Is_Untouched() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_user_data && s_done.empty() && s_flash["volume"] == 80 && s_flash["brightness"] == 40;
}

// ---- Tests ----

static void Only_a_yes_erases_anything() {
    Fill();
    ui_event_factory_reset();
    Message message = Wait_For_Message();
    CHECK(message.question && std::string(message.title) == "Factory reset?");
    CHECK(std::string(message.text) == "This erases your settings, Wi-Fi, alarms and to-dos. Music on the SD card stays.");
    CHECK(std::string(message.button) == "Erase" && std::string(message.cancel) == "Cancel");

    // Tapping again, and a yes to something else
    ui_event_factory_reset();
    const uint32_t other = Message_Ask("Forget this network?", "", "Forget");
    Event answer = {EVENT_ANSWER, {}};
    answer.answer = {other, true};
    Events_Publish(answer);
    answer.answer = {0, true};
    Events_Publish(answer);
    std::this_thread::sleep_for(100ms);
    CHECK(Is_Untouched());

    Messages_Closed(message.number, false);
    std::this_thread::sleep_for(100ms);
    CHECK(Is_Untouched());
    answer.answer = {message.number, true};  // It was already answered
    Events_Publish(answer);
    std::this_thread::sleep_for(100ms);
    CHECK(Is_Untouched() && SETTING_VOLUME.Get() == 80);

    message = Wait_For_Message();
    CHECK(message.number == other);
    Messages_Closed(other, false);
    CHECK(Wait_For_Message(100ms).number == 0);
}

static void Say_Yes() {
    ui_event_factory_reset();
    const Message message = Wait_For_Message();
    CHECK(message.question);
    Messages_Closed(message.number, true);
}

static void A_failure_is_told_and_nothing_restarts() {
    Fill();
    s_flash_works = false;
    Say_Yes();
    Message message = Wait_For_Message();
    CHECK(!message.question && std::string(message.title) == "Reset failed");
    CHECK(std::string(message.text) == "Old settings and Wi-Fi may return on restart. Alarms and to-dos are kept. Try again.");
    CHECK(Done() == "settings failed" && s_user_data);
    Messages_Closed(message.number, false);

    Fill();
    s_storage_works = false;
    Say_Yes();
    message = Wait_For_Message();
    CHECK(!message.question && std::string(message.title) == "Reset not finished");
    CHECK(Done() == "settings, user data failed");
    Messages_Closed(message.number, false);

    Fill();
    s_flash_erase_works = false;
    Say_Yes();
    message = Wait_For_Message();
    CHECK(!message.question && std::string(message.title) == "Reset not finished");
    CHECK(Done() == "settings, user data, settings, flash failed" && s_flash.empty());
    Messages_Closed(message.number, false);
    CHECK(s_restarts == 0);
    s_flash_erase_works = true;

    // Settings still work, and so does the next try, which the last test does
    SETTING_VOLUME.Set(33);
    CHECK(Settings_Save() && s_flash["volume"] == 33);
}

static void Everything_is_in_flash_before_the_restart() {
    Fill();
    s_changes_during_erase = 5;  // By another service
    Say_Yes();
    CHECK(Wait_For_Restart(1));
    CHECK(Done() == "settings, user data, settings, flash, restart");
    CHECK(!s_user_data && s_flash.empty());
    CHECK(s_bluetooth_forgets >= 1);
    CHECK(SETTING_VOLUME.Get() == 50 && SETTING_BRIGHTNESS.Get() == 100);

    // Changed by another service before the device is really off
    SETTING_VOLUME.Set(90);
    CHECK(!Settings_Save() && s_flash.empty());
    CHECK(Wait_For_Message(100ms).number == 0);
    s_changes_during_erase = 0;
}

// ---- Wi-Fi during a reset ----

static WifiStatus Status() {
    Event event = {EVENT_WIFI, {}};
    CHECK(Events_Latest(EVENT_WIFI, &event));
    return event.wifi;
}

static bool Becomes(WifiState state, const char* name) {
    for (int i = 0; i < 2000; i++) {
        const WifiStatus status = Status();
        if (status.state == state && std::string(status.name) == name) {
            return true;
        }
        std::this_thread::sleep_for(1ms);
    }
    return false;
}

static bool Holds() {
    for (int i = 0; i < 2000; i++) {
        {
            std::lock_guard<std::mutex> lock(s_radio.mutex);
            if (s_radio.next != NOWHERE) {
                return true;
            }
        }
        std::this_thread::sleep_for(1ms);
    }
    return false;
}

static void Join(const char* name, Step holds = NOWHERE) {
    {
        std::lock_guard<std::mutex> lock(s_radio.mutex);
        s_radio.holds = holds;
    }
    Wifi_Join(name, std::string(name) + "-password");
}

// What Wi-Fi is doing when the user says yes
enum Before { NOTHING, ONLINE, LINKING, ADDRESSING, CHECKING, CHECKING_AGAIN, FAILED, CANCELLED, REPLACED, BEFORES };

static void Prepare(Before before) {
    if (before != NOTHING) {
        Join("Work");
        CHECK(Becomes(WIFI_CONNECTED, "Work"));
    }
    switch (before) {
        case LINKING:
            Join("Home", LINKED);
            CHECK(Holds());
            break;
        case ADDRESSING:
            Join("Home", ADDRESSED);
            CHECK(Holds());
            break;
        case CHECKING:
            Join("Home", CHECKED);
            CHECK(Holds());
            break;
        case CHECKING_AGAIN:
            Join("Work", CHECKED);
            CHECK(Holds());
            break;
        case FAILED:
            Wifi_Join("Home", "wrong-password");
            CHECK(Becomes(WIFI_FAILED, "Home"));
            break;
        case CANCELLED:
            Join("Home", CHECKED);
            CHECK(Holds());
            Wifi_Cancel();
            break;
        case REPLACED:  // The service is still joining this one when the user already asks for another
            Join("Home", CHECKED);
            CHECK(Holds());
            Wifi_Join("Cafe", "wrong-password");
            break;
        default:
            break;
    }
}

static const char* const STEPS[] = {"before settings", "after settings", "before user data", "after user data",
                                    "before flash", "after flash", "before restart", "after restart"};
static constexpr int STEP_COUNT = sizeof(STEPS) / sizeof(STEPS[0]);
enum Action { JOIN_ENDS, NEW_JOIN, RETRY, ACTIONS };

static std::string s_step;
static Action s_action;
static std::atomic<int> s_pause_us;

static void Act(const std::string& step) {
    if (step != s_step) {
        return;
    }
    switch (s_action) {
        case JOIN_ENDS:
            Let_Go();
            break;
        case NEW_JOIN:
            Join("Cafe");
            break;
        default:
            Wifi_Retry();
            Let_Go();
            break;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(s_pause_us));  // Sometimes long enough to end, and sometimes not
}

static void Prepare_Reset(int before, int step, int action, int round) {
    Fill();
    s_step = STEPS[step];
    s_action = static_cast<Action>(action);
    s_pause_us = round % 3 * 4000;
    Prepare(static_cast<Before>(before));
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_done.clear();
    }
    s_meanwhile = Act;
}

static bool No_Network_Is_Stored() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_flash_texts["wifi_networks"].empty();
}

static void No_network_survives_a_reset_that_fails() {
    int round = 0, stored = 0, retried = 0, joined = 0;
    for (int before = 0; before < BEFORES; before++) {
        for (int step = 0; step < STEP_COUNT - 2; step++) {
            for (int action = 0; action < ACTIONS; action++) {
                for (int fails = step / 2; fails < 3; fails++) {  // The settings, the user data or the flash
                    Prepare_Reset(before, step, action, round++);
                    s_flash_works = fails != 0;
                    s_storage_works = fails != 1;
                    s_flash_erase_works = fails != 2;
                    Say_Yes();
                    // Not by its message, because the same one shows only once in a few seconds
                    for (int ms = 0; Done().find("failed") == std::string::npos && ms < 2000; ms++) {
                        std::this_thread::sleep_for(1ms);
                    }
                    CHECK(Done().find("failed") != std::string::npos);
                    std::this_thread::sleep_for(15ms);  // The last step can still be waiting for Wi-Fi
                    const Message message = Wait_For_Message(0ms);
                    Messages_Closed(message.number, false);
                    s_meanwhile = nullptr;
                    s_flash_works = s_storage_works = s_flash_erase_works = true;
                    std::this_thread::sleep_for(10ms);
                    Let_Go();
                    std::this_thread::sleep_for(10ms);

                    s_radio.joins = 0;
                    retried += Wifi_Retry();
                    std::this_thread::sleep_for(5ms);
                    joined += Status().state != WIFI_DISCONNECTED || s_radio.joins != 0 || !s_radio.network.empty();
                    CHECK(Settings_Save());
                    if (!SETTING_WIFI_NETWORKS.Get().empty() || !No_Network_Is_Stored()) {
                        stored++;
                        printf("  stored: before %d, %s, action %d, step %d fails\n", before, STEPS[step], action, fails);
                    }
                    Wifi_ForgetAll();
                    std::this_thread::sleep_for(5ms);
                }
            }
        }
    }
    printf("  %d resets: %d stored a network, %d could retry one, %d still used one\n", round, stored, retried, joined);
    CHECK(stored == 0 && retried == 0 && joined == 0);
}

// Each in a process of its own, because the settings stay closed after it. Returns the exit code
static int Reset_With_Wifi(int number) {
    const int round = number;
    const int before = number % BEFORES;
    const int step = number / BEFORES % STEP_COUNT;
    const int action = number / BEFORES / STEP_COUNT;
    Prepare_Reset(before, step, action, round);
    Say_Yes();
    CHECK(Wait_For_Restart(1));
    std::this_thread::sleep_for(20ms);
    Let_Go();
    std::this_thread::sleep_for(number % 40 == 0 ? 4000ms : 20ms);  // Longer than the settings task waits
    Settings_Save();
    std::lock_guard<std::mutex> lock(s_mutex);
    CHECK(s_flash.empty() && s_flash_texts.empty() && !s_user_data);
    return s_failures == 0 ? 0 : 1;
}

static void No_network_survives_a_reset(const char* program) {
    const int numbers = BEFORES * STEP_COUNT * ACTIONS;
    std::atomic<int> next(0), failed(0);
    std::vector<std::thread> workers;
    for (int i = 0; i < 8; i++) {
        workers.emplace_back([&] {
            for (int number = next++; number < numbers; number = next++) {
                if (std::system((std::string("\"") + program + "\" " + std::to_string(number)).c_str()) != 0) {
                    printf("  number %d failed\n", number);
                    failed++;
                }
            }
        });
    }
    for (std::thread& worker : workers) {
        worker.join();
    }
    printf("  %d resets\n", numbers);
    CHECK(failed == 0);
}

static StorageState Measure() {
    Event event;
    while (s_ui.Receive(&event, 0)) {
    }
    ui_event_measure_storage();
    while (s_ui.Receive(&event, 2000)) {
        if (event.type == EVENT_STORAGE) {
            return event.storage;
        }
    }
    CHECK(!"answered");
    return {};
}

static void Storage_is_measured_when_asked() {
    StorageState storage = Measure();
    CHECK(storage.card == STORAGE_CARD_READY);
    CHECK(storage.card_used_kb == 12u << 20 && storage.card_free_kb == 1012u << 20);
    CHECK(storage.internal_ready && storage.internal_used_kb == 36 && storage.internal_free_kb == 476);

    s_storage_works = false;
    s_card = SD_NO_CARD;
    storage = Measure();
    CHECK(storage.card == STORAGE_CARD_NONE && storage.card_used_kb == 0 && storage.card_free_kb == 0);
    CHECK(!storage.internal_ready && storage.internal_used_kb == 0 && storage.internal_free_kb == 0);
    s_card = SD_UNREADABLE;
    CHECK(Measure().card == STORAGE_CARD_UNREADABLE);
    s_card = SD_DRIVER_ERROR;
    CHECK(Measure().card == STORAGE_CARD_UNKNOWN);
    s_card = SD_READY;
    s_storage_works = true;
}

// The to-do list is tested by todo_tests.cpp. Here, what the screen asks for reaches it
static std::string s_todo_asked;
bool Todo_Add(const std::string& text) {
    s_todo_asked += "add " + text + ";";
    return true;
}
void Todo_Edit(uint32_t id, const std::string& text) { s_todo_asked += "edit " + std::to_string(id) + " " + text + ";"; }
void Todo_SetTicked(uint32_t id, bool ticked) {
    s_todo_asked += "tick " + std::to_string(id) + (ticked ? " yes;" : " no;");
}

// The upload service is tested by upload_tests.cpp
static std::string s_upload_asked;
void Upload_TurnOn() { s_upload_asked += "on;"; }
void Upload_TurnOff() { s_upload_asked += "off;"; }

static void The_upload_screen_turns_uploads_on_and_off() {
    ui_event_upload_on();
    ui_event_upload_off();
    CHECK(s_upload_asked == "on;off;");
}

// The same for the setup from a phone, see setup_tests.cpp
static std::string s_setup_asked;
void Setup_TurnOn() { s_setup_asked += "on;"; }
void Setup_TurnOff() { s_setup_asked += "off;"; }

static void The_phone_setup_screen_turns_it_on_and_off() {
    ui_event_setup_on();
    ui_event_setup_off();
    CHECK(s_setup_asked == "on;off;");
}

static void Screens_change_the_to_do_list() {
    ui_event_todo_add("Walk Benji");
    ui_event_todo_edit(3, "");
    ui_event_todo_tick(4, true);
    CHECK(s_todo_asked == "add Walk Benji;edit 3 ;tick 4 yes;");
}

// The timer itself is tested by alarm_tests.cpp. Here, what the screen asks for reaches it
static std::vector<uint32_t> s_timers;
static TimerState s_timer_state = TIMER_IDLE;
static TimerEnd s_timer_end = TIMER_RINGS;
bool Timer_Start(uint32_t seconds) {
    if (seconds == 0) {
        return false;
    }
    s_timers.push_back(seconds);
    return true;
}
TimerEvent Timer_Status(std::chrono::milliseconds* left) {
    if (left) {
        *left = std::chrono::milliseconds(1234);
    }
    return {s_timer_state, 600, 2, s_timer_end};
}
static std::vector<uint32_t> s_sleep_timers;
bool SleepTimer_Start(uint32_t seconds) {
    s_sleep_timers.push_back(seconds);
    return seconds != 0;
}
static bool s_song_plays = false;
bool SleepTimer_StartForSong() { return s_song_plays; }
static std::string s_timer_asked;
void Timer_Pause() { s_timer_asked += "pause "; }
void Timer_Resume() { s_timer_asked += "resume "; }
void Timer_Cancel() { s_timer_asked += "cancel "; }

static void Screens_start_the_timer_and_keep_the_custom_time() {
    CHECK(ui_event_timer_start(300) && !ui_event_timer_start(0));
    CHECK(s_timers == std::vector<uint32_t>{300});
    CHECK(SETTING_TIMER_CUSTOM.Get() == 15 * 60);  // Only a custom time is kept
    ui_event_set_timer_custom(4679);
    CHECK(SETTING_TIMER_CUSTOM.Get() == 4679);
    ui_event_set_timer_custom(1);
    CHECK(SETTING_TIMER_CUSTOM.Get() == 5);
    ui_event_set_timer_custom(100000);
    CHECK(SETTING_TIMER_CUSTOM.Get() == 24 * 60 * 60);

    for (const auto& [state, active] : {std::pair{TIMER_IDLE, false}, std::pair{TIMER_RUNNING, true},
                                        std::pair{TIMER_PAUSED, true}, std::pair{TIMER_RINGING, false}}) {
        s_timer_state = state;
        CHECK(ui_event_timer_active() == active);
    }
}

static void Screens_show_and_steer_the_timer() {
    for (const auto& [state, shown] :
         {std::pair{TIMER_RUNNING, UI_TIMER_RUNNING}, std::pair{TIMER_PAUSED, UI_TIMER_PAUSED},
          std::pair{TIMER_RINGING, UI_TIMER_FINISHED}, std::pair{TIMER_FINISHED, UI_TIMER_FINISHED}}) {
        s_timer_state = state;
        ui_timer_t timer = {};
        ui_event_timer_now(&timer);
        CHECK(timer.state == shown && timer.seconds == 600 && timer.left_ms == 1234);
    }
    s_timer_state = TIMER_IDLE;
    ui_timer_t timer = {UI_TIMER_RUNNING, 1, 1};
    ui_event_timer_now(&timer);
    CHECK(timer.state == UI_TIMER_NONE && timer.seconds == 0 && timer.left_ms == 0);

    s_timer_state = TIMER_RUNNING;
    for (const auto& [end, shown] :
         {std::pair{TIMER_RINGS, UI_TIMER_RINGS}, std::pair{TIMER_STOPS_MUSIC, UI_TIMER_STOPS_MUSIC},
          std::pair{TIMER_STOPS_AFTER_SONG, UI_TIMER_STOPS_AFTER_SONG}}) {
        s_timer_end = end;
        ui_event_timer_now(&timer);
        CHECK(timer.end == shown);
    }

    ui_event_timer_pause();
    ui_event_timer_resume();
    ui_event_timer_cancel();
    CHECK(s_timer_asked == "pause resume cancel ");
}

static PlayerState s_player_state = PLAYER_STOPPED;
static RadioState s_radio_state = RADIO_STOPPED;
PlayerEvent Player_Status() { return {s_player_state, REPEAT_OFF, false, 1, 0, 0}; }
RadioStatus Radio_Status() { return {s_radio_state, RadioFailure(), 0, "", "", ""}; }

static void Screens_start_the_sleep_timer() {
    CHECK(ui_event_sleep_timer_start(1800) && !ui_event_sleep_timer_start(0));
    CHECK((s_sleep_timers == std::vector<uint32_t>{1800, 0} && s_timers == std::vector<uint32_t>{300}));
    CHECK(!ui_event_sleep_timer_start_for_song());
    s_song_plays = true;
    CHECK(ui_event_sleep_timer_start_for_song());

    CHECK(ui_event_sound_on() == UI_SOUND_NONE);
    s_player_state = PLAYER_PAUSED;
    s_radio_state = RADIO_FAILED;
    CHECK(ui_event_sound_on() == UI_SOUND_NONE);
    s_player_state = PLAYER_PLAYING;
    CHECK(ui_event_sound_on() == UI_SOUND_MUSIC);
    s_radio_state = RADIO_CONNECTING;
    CHECK(ui_event_sound_on() == UI_SOUND_RADIO);
    s_radio_state = RADIO_PLAYING;
    CHECK(ui_event_sound_on() == UI_SOUND_RADIO);
}

// The same for the messages of the device, which mailbox_tests.cpp tests
static int s_messages_read;
void Mailbox_MarkRead() { s_messages_read++; }

static void Screens_change_the_messages() {
    ui_event_messages_read();
    CHECK(s_messages_read == 1);
    CHECK(SETTING_MESSAGES.Get() && SETTING_ASK_MOOD.Get() && SETTING_BEDTIME.Get() == 20 * 60 + 30);
    ui_event_set_messages(false);
    CHECK(!SETTING_MESSAGES.Get() && SETTING_ASK_MOOD.Get());
    ui_event_set_ask_mood(false);
    ui_event_set_bedtime(21 * 60);
    CHECK(!SETTING_ASK_MOOD.Get() && SETTING_BEDTIME.Get() == 21 * 60);
}

// The same for the mood question, which mood_tests.cpp tests
static int s_mood_skips;
static std::string s_moods;
static bool s_mood_taken = true;
void Mood_Skip() { s_mood_skips++; }
bool Mood_Choose(Mood mood) {
    s_moods += mood == MOOD_SAD ? "sad;" : mood == MOOD_NEUTRAL ? "neutral;" : "happy;";
    return s_mood_taken;
}

static void Not_today_and_the_faces_reach_the_mood_service() {
    ui_event_mood_skip();
    CHECK(s_mood_skips == 1);
    CHECK(ui_event_mood_choose(UI_MOOD_SAD) && ui_event_mood_choose(UI_MOOD_NEUTRAL) && ui_event_mood_choose(UI_MOOD_HAPPY));
    s_mood_taken = false;
    CHECK(!ui_event_mood_choose(UI_MOOD_HAPPY) && !ui_event_mood_choose(UI_MOOD_NONE));
    CHECK(s_moods == "sad;neutral;happy;happy;");
}

// And for the colours, which the mailbox unlocks
static int s_streak;
static bool s_colours_unlocked;
int Mailbox_TodoStreak() { return s_streak; }
bool Mailbox_ColoursUnlocked() { return s_colours_unlocked; }

static void Screens_change_the_colours() {
    int days = -1;
    s_streak = 3;
    CHECK(!ui_event_colours_unlocked(&days) && days == 3);
    s_colours_unlocked = true;
    s_streak = 0;
    CHECK(ui_event_colours_unlocked(&days) && days == 0);

    CHECK(SETTING_THEME.Get() == -1);
    ui_event_set_theme(338);
    CHECK(SETTING_THEME.Get() == 338);
    ui_event_set_theme(-1);
    CHECK(SETTING_THEME.Get() == -1);
}

// Last of all, because it is for good
static void A_shutdown_leaves_the_card_alone() {
    Event event;
    while (s_ui.Receive(&event, 0)) {
    }
    s_card_slow = true;
    ui_event_measure_storage();
    for (int i = 0; i < 2000 && !s_card_reading; i++) {
        std::this_thread::sleep_for(1ms);
    }
    CHECK(s_card_reading);
    System_LeaveCard();
    CHECK(!System_HasLeftCard());  // The card is still being read
    s_card_slow = false;
    for (int i = 0; i < 2000 && !System_HasLeftCard(); i++) {
        std::this_thread::sleep_for(1ms);
    }
    CHECK(System_HasLeftCard());
    const int reads = s_card_reads;
    const StorageState storage = Measure();
    CHECK(storage.card == STORAGE_CARD_UNKNOWN && storage.internal_ready);
    CHECK(s_card_reads == reads && System_HasLeftCard());
}

static void A_playlist_is_played_from_its_start() {
    ui_event_play_playlist(4);
    CHECK(s_played_playlist == 4 && s_played_song == LIBRARY_NO_SONG);
}

static void Screens_change_settings() {
    ui_event_set_brightness(33);
    ui_event_set_dim_after(60);
    ui_event_set_off_after(600);
    CHECK(SETTING_BRIGHTNESS.Get() == 33 && SETTING_DIM_AFTER.Get() == 60 && SETTING_OFF_AFTER.Get() == 600);

    ui_event_set_bass(4);
    ui_event_set_mid(-3);
    ui_event_set_treble(100);
    ui_event_set_volume_limit(70);
    CHECK(SETTING_BASS.Get() == 4 && SETTING_MID.Get() == -3 && SETTING_TREBLE.Get() == 6);
    ui_event_reset_tone();  // The volume limit is not part of the tone
    CHECK(SETTING_BASS.Get() == BASS_DEFAULT && SETTING_MID.Get() == MID_DEFAULT &&
          SETTING_TREBLE.Get() == TREBLE_DEFAULT && SETTING_VOLUME_LIMIT.Get() == 70);
    ui_event_set_volume_limit(0);
    CHECK(SETTING_VOLUME_LIMIT.Get() == 20);
}

static void A_screen_that_is_off_looks_for_no_networks() {
    static EventInbox inbox("Test", {EVENT_WIFI_LIST});
    Event event = {EVENT_SCREEN, {}};
    Event list;
    for (const ScreenState state : {SCREEN_OFF, SCREEN_DIMMED, SCREEN_ACTIVE}) {
        event.screen = state;
        Events_Publish(event);
        while (inbox.Receive(&list, 500)) {
        }
        ui_event_wifi_scan();  // A scan that starts is published at once
        CHECK(inbox.Receive(&list, 0) == (state != SCREEN_OFF));
    }
}

int main(int argc, char** argv) {
    g_started = true;  // See refusing_mutex.h
    CHECK(Settings_Start());
    CHECK(System_Start());
    CHECK(Wifi_Start());
    if (argc > 1) {
        const int result = Reset_With_Wifi(std::atoi(argv[1]));
        fflush(stdout);
        std::_Exit(result);
    }
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Storage_is_measured_when_asked);
    RUN(Screens_change_settings);
    RUN(Screens_change_the_to_do_list);
    RUN(Screens_start_the_timer_and_keep_the_custom_time);
    RUN(Screens_show_and_steer_the_timer);
    RUN(Screens_start_the_sleep_timer);
    RUN(The_upload_screen_turns_uploads_on_and_off);
    RUN(The_phone_setup_screen_turns_it_on_and_off);
    RUN(Not_today_and_the_faces_reach_the_mood_service);
    RUN(Screens_change_the_messages);
    RUN(Screens_change_the_colours);
    RUN(A_playlist_is_played_from_its_start);
    RUN(A_screen_that_is_off_looks_for_no_networks);
    RUN(Only_a_yes_erases_anything);
    RUN(A_failure_is_told_and_nothing_restarts);
    RUN(No_network_survives_a_reset_that_fails);
    printf("No_network_survives_a_reset\n");
    fflush(stdout);
    No_network_survives_a_reset(argv[0]);
    RUN(A_shutdown_leaves_the_card_alone);
    RUN(Everything_is_in_flash_before_the_restart);  // Last, because the service does not come back
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The tasks are still running
}
