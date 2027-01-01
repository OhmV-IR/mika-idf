// Tests for the alarm service in firmware that plays nothing else: no music, no radio and no sleep timer. See CMakeLists.txt
// for how to run them, and alarm_tests.cpp for everything else about alarms.
#include "AlarmService.h"
#include "AudioService.h"
#include "ClockService.h"
#include "DisplayService.h"
#include "Events.h"
#include "Messages.h"
#include "Services.h"
#include "SettingsStore.h"
#include "Storage.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>

#if FEATURE_PLAYBACK || CONFIG_MIKA_SLEEP_TIMER
#error "Left-out features stay on, see mika_config_header in main/features.cmake"
#endif

using namespace std::chrono_literals;

static std::atomic<int> s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- What the service needs ----

static constexpr time_t NOW = 1798761540;  // 2026-12-31 23:59 UTC
static std::atomic<time_t> s_utc = NOW;
static std::atomic<const AudioSource*> s_playing = nullptr;

bool Clock_Now(time_t* utc) {
    *utc = s_utc;
    return true;
}
struct tm Clock_ToLocal(time_t utc) {
    struct tm local = {};
#ifdef _WIN32
    gmtime_s(&local, &utc);
#else
    gmtime_r(&utc, &local);
#endif
    return local;
}
StorageLoadResult Storage_Load(const char*, std::string*) { return STORAGE_NO_FILE; }
bool Storage_Save(const char*, const std::string&) { return true; }
bool SettingsStore_Read(const char*, int32_t*) { return false; }
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Open() { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }
void Audio_Play(AudioSource& source) { s_playing = &source; }
bool Audio_IsCurrent(const AudioSource& source) { return s_playing == &source; }
void Audio_StopIf(const AudioSource& source) {
    const AudioSource* wanted = &source;
    s_playing.compare_exchange_strong(wanted, nullptr);
}
bool Display_Wake() { return false; }
void Display_KeepAwake(AwakeReason, std::chrono::seconds) {}
bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}
bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

// ----

static bool Wait_For(const std::function<bool()>& done) {
    for (int i = 0; i < 500; i++) {
        if (done()) {
            return true;
        }
        std::this_thread::sleep_for(10ms);
    }
    return false;
}

int main() {
    g_started = true;
    printf("An alarm and a timer ring, and stop, without anything that plays music\n");
    CHECK(Alarm_Start());
    CHECK(Wait_For([] { return Alarm_Add(0, 0, 0) == ALARM_OK; }));
    CHECK(s_playing == nullptr);
    s_utc = NOW + 60;
    CHECK(Wait_For([] { return s_playing != nullptr; }));
    Ringing_Snooze();
    CHECK(Wait_For([] { return s_playing == nullptr; }));
    CHECK(Alarm_List().size() == 1 && Alarm_List()[0].snoozed);

    CHECK(Timer_Start(1));
    CHECK(Wait_For([] { return s_playing != nullptr; }));
    CHECK(Timer_Status().state == TIMER_RINGING);
    Ringing_Stop();
    CHECK(Wait_For([] { return s_playing == nullptr; }));
    CHECK(Wait_For([] { return Timer_Status().state == TIMER_FINISHED; }));

    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The service's task never ends
}
