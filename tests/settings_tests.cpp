// Tests for the settings, with a store in memory instead of NVS. See CMakeLists.txt for how to run them.
#include "Events.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <string>
#include <thread>
#include <variant>
#include <vector>

using namespace std::chrono;

static std::atomic<int> s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// Besides the real ones in Settings.h, which are also checked for a key that is used twice
static IntSetting s_int("test_int", 20, 5, 300);
static BoolSetting s_bool("test_bool", true);
static TextSetting s_text("test_text", "nothing", 10);

// ---- The store ----

static std::mutex s_store_mutex;
static std::map<std::string, std::variant<int32_t, std::string>> s_stored;
static int s_writes = 0;
static std::atomic<bool> s_store_works = true;
static std::atomic<bool> s_store_waits = false;  // Holds up every write, as slow flash would
static std::atomic<bool> s_write_waiting = false;

// Called before and after every step of writing or erasing, to do what another task might do at that moment.
// Only for the thread that sets it, so not for the settings task.
static thread_local std::function<void()> s_meanwhile;

static void Meanwhile() {
    if (s_meanwhile) {
        s_meanwhile();
    }
}

bool SettingsStore_Open() {
    return s_store_works;
}

template <typename T>
static bool Read(const char* key, T* value) {
    std::lock_guard<std::mutex> lock(s_store_mutex);
    auto found = s_stored.find(key);
    if (found == s_stored.end() || !std::holds_alternative<T>(found->second)) {
        return false;
    }
    *value = std::get<T>(found->second);
    return true;
}

template <typename T>
static bool Write(const char* key, const T& value) {
    while (s_store_waits) {
        s_write_waiting = true;
        std::this_thread::sleep_for(milliseconds(1));
    }
    s_write_waiting = false;
    Meanwhile();
    bool works = s_store_works;
    if (works) {
        std::lock_guard<std::mutex> lock(s_store_mutex);
        s_stored[key] = value;
        s_writes++;
    }
    Meanwhile();
    return works;
}

bool SettingsStore_Read(const char* key, int32_t* value) { return Read(key, value); }
bool SettingsStore_Read(const char* key, std::string* value) { return Read(key, value); }
bool SettingsStore_Write(const char* key, int32_t value) { return Write(key, value); }
bool SettingsStore_Write(const char* key, const std::string& value) { return Write(key, value); }

// One by one, as NVS does
bool SettingsStore_Erase() {
    while (true) {
        Meanwhile();
        if (!s_store_works) {
            return false;
        }
        std::lock_guard<std::mutex> lock(s_store_mutex);
        if (s_stored.empty()) {
            return true;
        }
        s_stored.erase(s_stored.begin());
    }
}

static bool s_flash_erase_works = true;
bool SettingsStore_EraseFlash() {
    Meanwhile();
    if (s_flash_erase_works) {
        std::lock_guard<std::mutex> lock(s_store_mutex);
        s_stored.clear();
    }
    return s_flash_erase_works;
}

static int Writes() {
    std::lock_guard<std::mutex> lock(s_store_mutex);
    return s_writes;
}

static bool Is_Stored(const char* key) {
    std::lock_guard<std::mutex> lock(s_store_mutex);
    return s_stored.count(key) > 0;
}

static int32_t Stored_Int() {
    int32_t value = -1;
    SettingsStore_Read("test_int", &value);
    return value;
}

// Starting the settings again loads them again, as a restart does. The task keeps running, so start only one
bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    static bool started = false;
    if (!started) {
        std::thread(run).detach();
        started = true;
    }
    return true;
}

// Every test starts with nothing stored and nothing left to write
static void Start_Fresh() {
    Settings_Reset();
    CHECK(Settings_Save());
    CHECK(Settings_Start());
    std::lock_guard<std::mutex> lock(s_store_mutex);
    s_writes = 0;
}

// ---- The tests ----

static void Settings_start_with_their_defaults() {
    CHECK(s_int.Get() == 20);
    CHECK(s_bool.Get());
    CHECK(s_text.Get() == "nothing");
    CHECK(SETTING_VOLUME.Get() == 50);
    CHECK(SETTING_BRIGHTNESS.Get() == 100);
}

static void Changes_apply_immediately_and_survive_a_restart() {
    s_int.Set(42);
    s_bool.Set(false);
    CHECK(s_text.Set("hello"));
    CHECK(s_int.Get() == 42 && !s_bool.Get() && s_text.Get() == "hello");
    CHECK(Writes() == 0);

    CHECK(Settings_Save());
    CHECK(Writes() == 3);  // Only those that changed
    CHECK(Settings_Save());
    CHECK(Writes() == 3);
    CHECK(Settings_Start());
    CHECK(s_int.Get() == 42 && !s_bool.Get() && s_text.Get() == "hello");
}

static void New_values_are_kept_within_the_limits() {
    s_int.Set(4);
    CHECK(s_int.Get() == 5);
    s_int.Set(INT32_MAX);
    CHECK(s_int.Get() == 300);
    CHECK(s_text.Set("ten chars!"));
    CHECK(!s_text.Set("eleven char"));
    CHECK(!s_text.Set(std::string("zero\0byte", 9)));
    CHECK(s_text.Get() == "ten chars!");
    CHECK(s_text.Set(""));
    CHECK(Settings_Save() && Settings_Start());
    CHECK(s_text.Get().empty());
}

static void Bad_stored_values_fall_back_to_defaults() {
    auto start_with = [](std::variant<int32_t, std::string> number, std::variant<int32_t, std::string> flag,
                         std::variant<int32_t, std::string> text) {
        {
            std::lock_guard<std::mutex> lock(s_store_mutex);
            s_stored = {{"test_int", number}, {"test_bool", flag}, {"test_text", text}, {"from_the_future", 7}};
        }
        CHECK(Settings_Start());
    };
    start_with(300, 0, "ok");
    CHECK(s_int.Get() == 300 && !s_bool.Get() && s_text.Get() == "ok");
    start_with(301, 2, "far too long");
    CHECK(s_int.Get() == 20 && s_bool.Get() && s_text.Get() == "nothing");
    start_with(4, -1, std::string("a\0b", 3));
    CHECK(s_int.Get() == 20 && s_bool.Get() && s_text.Get() == "nothing");
    start_with("20", "1", 5);  // Of another type
    CHECK(s_int.Get() == 20 && s_bool.Get() && s_text.Get() == "nothing");
    CHECK(Is_Stored("from_the_future") && Writes() == 0);  // A newer firmware may want them back
}

static void Listeners_are_told_what_changed() {
    EventInbox inbox("listener", {EVENT_SETTING, EVENT_CLOCK});
    Event event;
    s_int.Set(20);  // It is 20 already
    CHECK(!inbox.Receive(&event, 0));

    Event clock = {EVENT_CLOCK, {}};
    clock.clock = {};
    Events_Publish(clock);
    for (int i = 21; i <= 200; i++) {  // Far more than an inbox holds
        s_int.Set(i);
    }
    s_text.Set("new");
    CHECK(inbox.Receive(&event, 0) && event.type == EVENT_CLOCK);
    CHECK(inbox.Receive(&event, 0) && event.type == EVENT_SETTING && event.setting == &s_int);
    CHECK(s_int.Get() == 200);
    s_int.Set(201);  // Received the last one, so tell it again
    CHECK(inbox.Receive(&event, 0) && event.setting == &s_text);
    CHECK(inbox.Receive(&event, 0) && event.setting == &s_int);
    CHECK(!inbox.Receive(&event, 0));
}

static void Listener_can_change_settings_itself() {
    EventInbox inbox("corrects", {EVENT_SETTING});
    s_int.Set(107);
    Event event;
    int events = 0;
    while (events < 10 && inbox.Receive(&event, 0)) {
        s_int.Set(s_int.Get() / 10 * 10);
        events++;
    }
    CHECK(events == 2 && s_int.Get() == 100);
}

static void Reset_restores_every_default() {
    s_int.Set(42);
    CHECK(s_text.Set("hello"));
    CHECK(Settings_Save());
    {
        std::lock_guard<std::mutex> lock(s_store_mutex);
        s_stored["from_the_future"] = 7;
    }
    s_bool.Set(false);  // Not written yet
    int writes = Writes();

    EventInbox inbox("listener", {EVENT_SETTING});
    Settings_Reset();
    CHECK(s_int.Get() == 20 && s_bool.Get() && s_text.Get() == "nothing");
    Event event;
    int events = 0;
    while (inbox.Receive(&event, 0)) {
        CHECK(event.setting == &s_int || event.setting == &s_bool || event.setting == &s_text);
        events++;
    }
    CHECK(events == 3);  // Not for volume and brightness, which were at their defaults

    s_text.Set("after");
    CHECK(Settings_Save());
    CHECK(Writes() == writes + 1);
    CHECK(!Is_Stored("test_int") && !Is_Stored("test_bool") && !Is_Stored("from_the_future"));
    CHECK(Settings_Start());
    CHECK(s_int.Get() == 20 && s_bool.Get() && s_text.Get() == "after");
}

static void Failed_write_is_kept_for_later() {
    s_int.Set(42);
    CHECK(Settings_Save());
    s_store_works = false;
    s_int.Set(43);
    CHECK(!Settings_Save());
    CHECK(!Settings_Save());
    CHECK(s_int.Get() == 43 && Stored_Int() == 42);
    s_store_works = true;
    CHECK(Settings_Save());
    CHECK(Stored_Int() == 43);

    s_store_works = false;
    Settings_Reset();
    s_bool.Set(false);
    CHECK(!Settings_Save());
    CHECK(Stored_Int() == 43 && !Is_Stored("test_bool"));
    s_store_works = true;
    CHECK(Settings_Save());
    CHECK(!Is_Stored("test_int") && Is_Stored("test_bool"));
}

static void Without_a_store_settings_still_work() {
    s_store_works = false;
    CHECK(!Settings_Start());
    s_int.Set(42);
    CHECK(s_int.Get() == 42);
    CHECK(!Settings_Save());
    s_store_works = true;
}

// Also that Get and Set do not wait for flash
static void Change_during_a_write_is_written_next() {
    for (bool reset : {false, true}) {
        Start_Fresh();
        s_int.Set(42);
        s_store_waits = true;
        std::thread writer([] { CHECK(Settings_Save()); });
        while (!s_write_waiting) {
            std::this_thread::yield();
        }
        std::atomic<bool> done(false);
        std::thread changer([&done, reset] {
            if (reset) {
                Settings_Reset();
            } else {
                s_int.Set(43);
            }
            done = s_int.Get() == (reset ? 20 : 43);
        });
        auto start = steady_clock::now();
        while (!done && steady_clock::now() - start < seconds(10)) {
            std::this_thread::yield();
        }
        CHECK(done && s_write_waiting);
        s_store_waits = false;
        writer.join();
        changer.join();
        CHECK(Stored_Int() == 42);
        CHECK(Settings_Save());
        CHECK(Stored_Int() == (reset ? -1 : 43));
    }
}

static void Change_after_a_reset_during_a_write_is_kept() {
    s_int.Set(42);
    s_text.Set("before");
    s_meanwhile = [] {
        s_meanwhile = nullptr;  // Only once. The save still has to come to the other setting
        Settings_Reset();
        s_int.Set(43);
        s_text.Set("after");
    };
    Settings_Save();
    CHECK(Settings_Save());
    CHECK(Settings_Start());
    CHECK(s_int.Get() == 43 && s_text.Get() == "after");
}

// Sets, resets, saves and failures in a random order, also in the middle of a save. Power could be cut at any of these
// moments, so it checks each time what a restart would load
static void Restart_never_loads_a_wrong_value() {
    struct Tested {
        std::function<std::string()> get;
        std::function<void(int)> set;
        std::function<std::string()> stored;      // What a restart would load
        std::set<std::string> since_saved = {};  // Every value it had since the last save that worked
    };
    auto stored_int = [](const char* key, int32_t value) {
        SettingsStore_Read(key, &value);
        return std::to_string(value);
    };
    Tested tested[] = {
        {[] { return std::to_string(s_int.Get()); }, [](int n) { s_int.Set(5 + n); },
         [&] { return stored_int("test_int", 20); }},
        {[] { return std::to_string((int)s_bool.Get()); }, [](int n) { s_bool.Set(n % 2 == 0); },
         [&] { return stored_int("test_bool", 1); }},
        {[] { return s_text.Get(); }, [](int n) { s_text.Set(std::to_string(n)); },
         [] {
             std::string value = "nothing";
             SettingsStore_Read("test_text", &value);
             return value;
         }},
    };
    std::mt19937 random(1196);
    int wrong = 0, resets = 0, failures = 0;

    auto note_values = [&] {
        for (Tested& setting : tested) {
            setting.since_saved.insert(setting.get());
        }
    };
    auto do_something = [&] {
        unsigned action = random() % 16;
        if (action < 6) {
            tested[random() % 3].set((int)(random() % 200));
        } else if (action == 6) {
            Settings_Reset();
            resets++;
        } else if (action == 7) {
            s_store_works = random() % 3 != 0;
        }
        note_values();
        for (Tested& setting : tested) {
            wrong += setting.since_saved.count(setting.stored()) == 0;
        }
    };
    note_values();
    for (int round = 0; round < 20000; round++) {
        s_meanwhile = do_something;
        for (unsigned i = random() % 4; i > 0; i--) {
            do_something();
            failures += !Settings_Save();
        }
        s_meanwhile = nullptr;
        s_store_works = true;
        wrong += !Settings_Save();
        for (Tested& setting : tested) {
            const std::string value = setting.get();
            wrong += setting.stored() != value;
            setting.since_saved = {value};
        }
    }
    printf("  %d resets, %d failed saves, %d wrong\n", resets, failures, wrong);
    CHECK(wrong == 0 && resets > 1000 && failures > 1000);
}

static void Many_tasks_can_change_settings_at_once() {
    std::atomic<bool> stop(false);
    std::atomic<int> wrong(0);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; t++) {
        threads.emplace_back([t, &wrong] {
            const std::string mine(10, (char)('a' + t));
            for (int i = 0; i < 5000; i++) {
                s_int.Set(5 + i % 200);
                s_text.Set(mine);
                std::string text = s_text.Get();  // Never half of one and half of another
                wrong += text != "nothing" && (text.size() != 10 || text.find_first_not_of(text[0]) != text.npos);
                if (t == 0 && i % 1000 == 0) {
                    Settings_Reset();
                }
            }
        });
    }
    std::thread saver([&stop, &wrong] {
        while (!stop) {
            wrong += !Settings_Save();
        }
    });
    for (std::thread& thread : threads) {
        thread.join();
    }
    stop = true;
    saver.join();
    CHECK(wrong == 0);
    CHECK(Settings_Save());
    std::string text;
    CHECK(Stored_Int() == s_int.Get());
    CHECK(SettingsStore_Read("test_text", &text) && text == s_text.Get());
}

// This one takes several seconds, because it waits for the real delay
static void Written_once_after_the_last_change() {
    for (int i = 0; i < 40; i++) {  // Drag a slider for 4 seconds, longer than the delay
        s_int.Set(100 + i);
        CHECK(Writes() == 0);
        std::this_thread::sleep_for(milliseconds(100));
    }
    std::this_thread::sleep_for(milliseconds(2000));
    CHECK(Writes() == 0);
    std::this_thread::sleep_for(milliseconds(3000));
    CHECK(Writes() == 1 && Stored_Int() == 139);

    Settings_Reset();
    CHECK(Stored_Int() == 139);
    std::this_thread::sleep_for(milliseconds(5000));
    CHECK(!Is_Stored("test_int"));
}

// By another task, at every step of the reset and after it
static void Nothing_is_saved_after_the_flash_is_erased() {
    s_int.Set(43);
    CHECK(s_text.Set("a password") && Settings_Save() && Is_Stored("test_text"));

    // If it fails, settings go on working, and none of the old values is left
    s_flash_erase_works = false;
    CHECK(!Settings_EraseFlash());
    CHECK(s_int.Get() == 20 && !Is_Stored("test_int") && !Is_Stored("test_text"));
    s_int.Set(44);
    CHECK(Settings_Save() && Stored_Int() == 44);
    s_store_works = false;
    CHECK(!Settings_EraseFlash());
    s_store_works = true;
    CHECK(Settings_Save() && !Is_Stored("test_int"));

    s_int.Set(45);
    CHECK(Settings_Save());
    s_flash_erase_works = true;
    std::atomic<bool> stop(false);
    std::thread changer([&stop] {
        for (int i = 0; !stop; i++) {
            s_text.Set("new " + std::to_string(i % 100000));
            Settings_Save();
        }
    });
    CHECK(Settings_EraseFlash());
    std::this_thread::sleep_for(milliseconds(4000));  // Longer than the settings task waits
    CHECK(!Is_Stored("test_int") && !Is_Stored("test_text"));
    stop = true;
    changer.join();
    s_int.Set(46);
    CHECK(!Settings_Save() && !Is_Stored("test_int"));
}

int main() {
    g_started = true;  // See refusing_mutex.h
#define RUN(test) (printf("%s\n", #test), Start_Fresh(), test())
    RUN(Settings_start_with_their_defaults);
    RUN(Changes_apply_immediately_and_survive_a_restart);
    RUN(New_values_are_kept_within_the_limits);
    RUN(Bad_stored_values_fall_back_to_defaults);
    RUN(Listeners_are_told_what_changed);
    RUN(Listener_can_change_settings_itself);
    RUN(Reset_restores_every_default);
    RUN(Failed_write_is_kept_for_later);
    RUN(Without_a_store_settings_still_work);
    RUN(Change_during_a_write_is_written_next);
    RUN(Change_after_a_reset_during_a_write_is_kept);
    RUN(Restart_never_loads_a_wrong_value);
    RUN(Many_tasks_can_change_settings_at_once);
    RUN(Written_once_after_the_last_change);
    RUN(Nothing_is_saved_after_the_flash_is_erased);  // Last, because nothing opens the store again
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The settings task is still running
}
