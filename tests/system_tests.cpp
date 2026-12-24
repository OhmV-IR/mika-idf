// Tests for the factory reset and the storage sizes, with the real settings, messages and events, and pretend flash.
// See CMakeLists.txt for how to run them.
#include "Events.h"
#include "Messages.h"
#include "SD_Card.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "Storage.h"
#include "SystemService.h"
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

static std::mutex s_mutex;
static std::map<std::string, int32_t> s_flash;  // Settings
static bool s_user_data = true;
static std::vector<std::string> s_done;  // What happened to flash, in order
static bool s_flash_works = true;        // For settings
static bool s_storage_works = true;
static int s_changes_during_erase;  // So many settings change while the user data is erased
static std::condition_variable s_restarted;
static int s_restarts;

static bool Do(const char* what, bool works) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_done.push_back(std::string(what) + (works ? "" : " failed"));
    return works;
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
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char* key, int32_t value) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_flash_works) {
        s_flash[key] = value;
    }
    return s_flash_works;
}
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() {
    const bool works = Do("settings", s_flash_works);
    std::lock_guard<std::mutex> lock(s_mutex);
    if (works) {
        s_flash.clear();
    }
    return works;
}

static bool s_flash_erase_works = true;
bool SettingsStore_EraseFlash() {
    return Do("flash", s_flash_erase_works);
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
SD_Result SD_GetUsage(uint64_t* used, uint64_t* total) {
    if (s_card == SD_READY) {
        *used = 12ull << 30;
        *total = 1024ull << 30;
    }
    return s_card;
}

// Like the real one, it never returns. The next test goes on with the task that starts then
void esp_restart() {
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
    CHECK(SETTING_VOLUME.Get() == 50 && SETTING_BRIGHTNESS.Get() == 100);

    // Changed by another service before the device is really off
    SETTING_VOLUME.Set(90);
    CHECK(!Settings_Save() && s_flash.empty());
    CHECK(Wait_For_Message(100ms).number == 0);
    s_changes_during_erase = 0;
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
    CHECK(storage.card == CARD_READY);
    CHECK(storage.card_used_kb == 12u << 20 && storage.card_free_kb == 1012u << 20);
    CHECK(storage.internal_ready && storage.internal_used_kb == 36 && storage.internal_free_kb == 476);

    s_storage_works = false;
    s_card = SD_NO_CARD;
    storage = Measure();
    CHECK(storage.card == CARD_NONE && storage.card_used_kb == 0 && storage.card_free_kb == 0);
    CHECK(!storage.internal_ready && storage.internal_used_kb == 0 && storage.internal_free_kb == 0);
    s_card = SD_UNREADABLE;
    CHECK(Measure().card == CARD_UNREADABLE);
    s_card = SD_DRIVER_ERROR;
    CHECK(Measure().card == CARD_UNKNOWN);
    s_card = SD_READY;
    s_storage_works = true;
}

static void Screens_change_settings() {
    ui_event_set_brightness(33);
    ui_event_set_dim_after(60);
    ui_event_set_off_after(600);
    CHECK(SETTING_BRIGHTNESS.Get() == 33 && SETTING_DIM_AFTER.Get() == 60 && SETTING_OFF_AFTER.Get() == 600);
}

int main() {
    g_started = true;  // See refusing_mutex.h
    CHECK(Settings_Start());
    CHECK(System_Start());
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Storage_is_measured_when_asked);
    RUN(Screens_change_settings);
    RUN(Only_a_yes_erases_anything);
    RUN(A_failure_is_told_and_nothing_restarts);
    RUN(Everything_is_in_flash_before_the_restart);  // Last, because the service does not come back
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The tasks are still running
}
