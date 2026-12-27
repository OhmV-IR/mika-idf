// Tests for the button, with a pretend pin that bounces like a real one, and with the real idle timer.
// See CMakeLists.txt for how to run them.
#include "ButtonGestures.h"
#include "DisplayService.h"
#include "Display_ST77916.h"
#include "Events.h"
#include "InputService.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"

#include "driver/gpio.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono;
using namespace std::chrono_literals;

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- What the services need ----

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char*, int32_t*) { return false; }
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }
bool Backlight_Init() { return true; }
void Set_Backlight(uint32_t) {}

static std::atomic<bool> s_tasks_start = true;
bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    if (s_tasks_start) {
        std::thread(run).detach();
    }
    return s_tasks_start;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

static std::atomic<int> s_level = 1;
static bool s_pin_works = true;
static gpio_config_t s_pin = {};

esp_err_t gpio_config(const gpio_config_t* config) {
    s_pin = *config;
    return s_pin_works ? ESP_OK : -1;
}
int gpio_get_level(gpio_num_t pin) { return pin == GPIO_NUM_0 ? s_level.load() : 1; }

// ---- Telling presses apart, with a clock that only moves when told to ----

// The same numbers on every PC
static std::mt19937 s_random;

static milliseconds Random(int from, int to) {
    return milliseconds(from + (int)(s_random() % (unsigned)(to - from + 1)));
}

using Presses = std::vector<PressKind>;

struct Finger {
    Debouncer debouncer;
    PressDetector detector;
    ButtonTime now = ButtonTime() + 1h;
    ButtonTime next_read = now;
    int slowest_read = 5;  // In milliseconds
    Presses presses;

    void Pin(bool down, milliseconds time) {
        for (const auto end = now + time; now < end; now += 1ms) {
            if (now >= next_read) {
                next_read = now + Random(5, slowest_read);
                if (auto kind = detector.Update(debouncer.Update(down, now), now)) {
                    presses.push_back(*kind);
                }
            }
        }
    }

    // The contacts bounce at the start of this time
    void Hold(bool down, milliseconds time, milliseconds bounce = 0ms) {
        const auto end = now + time;
        const auto settled = now + bounce;
        for (bool level = down; now < settled; level = !level) {
            Pin(level, std::min<milliseconds>(Random(1, 4), duration_cast<milliseconds>(settled - now)));
        }
        Pin(down, duration_cast<milliseconds>(end - now));
    }

    Presses Take() {
        Presses taken;
        std::swap(taken, presses);
        return taken;
    }
};

static void Each_kind_at_the_right_moment() {
    Finger finger;
    finger.Hold(true, 100ms);
    finger.Hold(false, 340ms);
    CHECK(finger.Take().empty());  // A second press could still follow
    finger.Hold(false, 60ms);
    CHECK(finger.Take() == Presses{PRESS_SINGLE});

    finger.Hold(true, 100ms);
    finger.Hold(false, 100ms);
    finger.Hold(true, 50ms);  // Noticed without waiting for the release
    CHECK(finger.Take() == Presses{PRESS_DOUBLE});
    finger.Hold(true, 5s);
    finger.Hold(false, 1s);
    CHECK(finger.Take().empty());

    finger.Hold(true, 590ms);
    CHECK(finger.Take().empty());
    finger.Hold(true, 60ms);  // Also without waiting for the release
    CHECK(finger.Take() == Presses{PRESS_LONG});
    finger.Hold(true, 60s);
    finger.Hold(false, 1s);
    CHECK(finger.Take().empty());
}

static void Presses_that_follow_each_other() {
    Finger finger;
    finger.Hold(true, 100ms);
    finger.Hold(false, 500ms);  // Too slow for a double press
    finger.Hold(true, 100ms);
    finger.Hold(false, 500ms);
    CHECK((finger.Take() == Presses{PRESS_SINGLE, PRESS_SINGLE}));

    for (int i = 0; i < 4; i++) {
        finger.Hold(true, 80ms);
        finger.Hold(false, 80ms);
    }
    finger.Hold(false, 1s);
    CHECK((finger.Take() == Presses{PRESS_DOUBLE, PRESS_DOUBLE}));

    finger.Hold(true, 800ms);
    finger.Hold(false, 80ms);
    finger.Hold(true, 80ms);  // Does not belong to the long press
    finger.Hold(false, 1s);
    CHECK((finger.Take() == Presses{PRESS_LONG, PRESS_SINGLE}));
}

static void Short_glitches_are_no_presses() {
    Finger finger;
    for (int i = 0; i < 1000; i++) {
        finger.Hold(true, Random(1, 20));
        finger.Hold(false, Random(6, 100));
    }
    finger.Hold(false, 1s);
    CHECK(finger.Take().empty());

    for (int i = 0; i < 25; i++) {  // The contact is lost for a moment while the button is held
        finger.Hold(true, Random(30, 60));
        finger.Hold(false, Random(1, 20));
    }
    finger.Hold(true, 50ms);
    finger.Hold(false, 1s);
    CHECK(finger.Take() == Presses{PRESS_LONG});
}

static void Every_way_people_press() {
    static constexpr int TIMES = 20000;
    Finger finger;
    finger.slowest_read = 10;  // Something else was busy
    int wrong = 0;
    for (int i = 0; i < TIMES; i++) {
        const auto kind = (PressKind)(s_random() % PRESS_KIND_COUNT);
        if (kind == PRESS_LONG) {
            finger.Hold(true, Random(660, 3000), Random(0, 15));
        } else {
            finger.Hold(true, Random(60, 550), Random(0, 15));
            if (kind == PRESS_DOUBLE) {
                finger.Hold(false, Random(60, 300), Random(0, 15));
                finger.Hold(true, Random(60, 1000), Random(0, 15));
            }
        }
        finger.Hold(false, Random(420, 2000), Random(0, 15));
        wrong += finger.Take() != Presses{kind};
    }
    printf("  %d of %d presses were wrong\n", wrong, TIMES);
    CHECK(wrong == 0);
}

static void Buttons_do_not_affect_each_other() {
    Finger one;
    Finger other;
    for (int i = 0; i < 2; i++) {  // One is pressed twice, and the other is held all the time
        one.Hold(true, 100ms);
        other.Hold(true, 100ms);
        one.Hold(false, 100ms);
        other.Hold(true, 100ms);
    }
    one.Hold(false, 500ms);
    other.Hold(true, 500ms);
    CHECK(one.Take() == Presses{PRESS_DOUBLE});
    CHECK(other.Take() == Presses{PRESS_LONG});
}

// ---- The service, with the real clock and idle timer ----

static void Button_is(bool down, milliseconds time) {
    s_level = down ? 0 : 1;
    std::this_thread::sleep_for(time);
}

static bool Got(EventInbox& inbox, PressKind kind) {
    Event event;
    return inbox.Receive(&event, 2000) && event.type == EVENT_BUTTON && event.button.button == BUTTON_BOOT &&
           event.button.kind == kind;
}

static bool Got(EventInbox& inbox, ScreenState state) {
    Event event;
    return inbox.Receive(&event, 2000) && event.type == EVENT_SCREEN && event.screen == state;
}

static bool Nothing_more(EventInbox& inbox) {
    Event event;
    return !inbox.Receive(&event, 700);
}

static void Service_reports_a_failure() {
    s_pin_works = false;
    CHECK(!Input_Start());
    s_pin_works = true;
    s_tasks_start = false;
    CHECK(!Input_Start());
    s_tasks_start = true;
}

static void Service_sends_events() {
    EventInbox buttons("test", {EVENT_BUTTON});
    CHECK(Input_Start());
    CHECK(s_pin.pin_bit_mask == 1 && s_pin.mode == GPIO_MODE_INPUT && s_pin.pull_up_en == GPIO_PULLUP_ENABLE);
    CHECK(Nothing_more(buttons));

    Button_is(true, 100ms);
    Button_is(false, 0ms);
    CHECK(Got(buttons, PRESS_SINGLE));

    Button_is(true, 100ms);
    Button_is(false, 100ms);
    Button_is(true, 100ms);
    Button_is(false, 0ms);
    CHECK(Got(buttons, PRESS_DOUBLE));
    CHECK(Nothing_more(buttons));
}

static void Long_press_turns_the_screen_off_and_on() {
    EventInbox buttons("test", {EVENT_BUTTON});
    EventInbox screen("test", {EVENT_SCREEN});
    for (int i = 0; i < 2; i++) {
        Button_is(true, 0ms);
        CHECK(Got(screen, SCREEN_OFF));  // While the button is still down
        CHECK(Got(buttons, PRESS_LONG));
        CHECK(Nothing_more(screen));  // It stays off, also after the release
        Button_is(false, 0ms);
        CHECK(Nothing_more(screen));

        Button_is(true, 0ms);
        CHECK(Got(screen, SCREEN_ACTIVE));
        Button_is(true, 1000ms);  // Long, but it does not turn off again
        Button_is(false, 0ms);
        CHECK(Nothing_more(screen));
        CHECK(Nothing_more(buttons));
    }
}

static void Press_that_wakes_does_nothing_else() {
    EventInbox buttons("test", {EVENT_BUTTON});
    EventInbox screen("test", {EVENT_SCREEN});
    for (milliseconds held : {100ms, 1000ms}) {
        for (ScreenState state : {SCREEN_DIMMED, SCREEN_OFF}) {
            if (state == SCREEN_OFF) {
                Display_TurnOff();
                CHECK(Got(screen, SCREEN_OFF));
            } else {
                Event event;
                CHECK(screen.Receive(&event, 7000) && event.screen == SCREEN_DIMMED);  // See SETTING_DIM_AFTER in main
            }
            Button_is(true, held);
            Button_is(false, 0ms);
            CHECK(Got(screen, SCREEN_ACTIVE));
            CHECK(Nothing_more(buttons));

            Button_is(true, 100ms);  // The next press counts
            Button_is(false, 0ms);
            CHECK(Got(buttons, PRESS_SINGLE));
            CHECK(Nothing_more(buttons));
        }
    }
}

// Only the second press counts, so it is a single one
static void Double_press_on_a_dark_screen() {
    EventInbox buttons("test", {EVENT_BUTTON});
    Display_TurnOff();
    Button_is(true, 100ms);
    Button_is(false, 100ms);
    Button_is(true, 100ms);
    Button_is(false, 0ms);
    CHECK(Got(buttons, PRESS_SINGLE));
    CHECK(Nothing_more(buttons));
}

static void Publish_Ringing(bool alarm, bool timer) {
    Event event = {EVENT_ALARM, {}};
    event.alarm.alarm = alarm;
    event.alarm.timer = timer;
    Events_Publish(event);
}

static bool Got_Ringing(EventInbox& inbox, PressKind kind, bool ringing) {
    Event event;
    return inbox.Receive(&event, 2000) && event.type == EVENT_BUTTON && event.button.kind == kind &&
           event.button.ringing == ringing;
}

static void A_press_while_something_rings_says_so_and_does_nothing_else() {
    Display_Wake();
    EventInbox buttons("test", {EVENT_BUTTON});
    EventInbox screen("test", {EVENT_SCREEN});
    for (const bool alarm : {true, false}) {
        Publish_Ringing(alarm, !alarm);
        Button_is(true, 100ms);
        Button_is(false, 0ms);
        CHECK(Got_Ringing(buttons, PRESS_SINGLE, true));
        Button_is(true, 900ms);  // A long press does not turn the screen off
        Button_is(false, 0ms);
        CHECK(Got_Ringing(buttons, PRESS_LONG, true));
        CHECK(Nothing_more(screen));
    }

    // It also counts on a dark screen, which it wakes
    Display_TurnOff();
    CHECK(Got(screen, SCREEN_OFF));
    Button_is(true, 100ms);
    Button_is(false, 0ms);
    CHECK(Got(screen, SCREEN_ACTIVE));
    CHECK(Got_Ringing(buttons, PRESS_SINGLE, true));

    // As it was when the button went down, also if the ringing ended since
    Button_is(true, 100ms);
    Publish_Ringing(false, false);
    Button_is(false, 0ms);
    CHECK(Got_Ringing(buttons, PRESS_SINGLE, true));
    Button_is(true, 100ms);
    Button_is(false, 0ms);
    CHECK(Got_Ringing(buttons, PRESS_SINGLE, false));
}

int main() {
    g_started = true;  // See refusing_mutex.h
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Each_kind_at_the_right_moment);
    RUN(Presses_that_follow_each_other);
    RUN(Short_glitches_are_no_presses);
    RUN(Every_way_people_press);
    RUN(Buttons_do_not_affect_each_other);
    RUN(Service_reports_a_failure);
    CHECK(Display_Start());
    RUN(Service_sends_events);
    RUN(Long_press_turns_the_screen_off_and_on);
    SETTING_DIM_AFTER.Set(5);  // The shortest
    RUN(Press_that_wakes_does_nothing_else);
    RUN(Double_press_on_a_dark_screen);
    RUN(A_press_while_something_rings_says_so_and_does_nothing_else);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures ? 1 : 0);  // The services' tasks are still running
}
