// Tests how the real PowerBoard.cpp puts the device to sleep, with a pretend chip. See CMakeLists.txt for how to run
// them.
//
// Like the real chip, the pretend one leaves the button's pin with the RTC controller after a button wake, and then the
// pin reads 0 as a GPIO until rtc_gpio_deinit.
#include "PowerBoard.h"
#include "fake_board.h"

#include <cstdio>
#include <initializer_list>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

struct Asleep {};       // Thrown by the deep sleep, which never returns
struct StillAwake {};   // Thrown after an hour, so that an endless wait fails instead of hanging

static bool s_rtc_pin;          // The pin belongs to the RTC controller
static uint32_t s_ms;
static uint32_t s_held_until;   // The button is down before this time
static bool s_button_wakes;
static int s_wake_level;
static esp_sleep_wakeup_cause_t s_cause;

int gpio_set_direction(gpio_num_t, gpio_mode_t) { return 0; }  // Leaves the pin where it is, as ESP-IDF's does
int gpio_pullup_en(gpio_num_t) { return 0; }
int gpio_get_level(gpio_num_t) { return s_rtc_pin || s_ms < s_held_until ? 0 : 1; }
int rtc_gpio_deinit(gpio_num_t) {
    s_rtc_pin = false;
    return 0;
}
int rtc_gpio_pullup_en(gpio_num_t) { return 0; }
int rtc_gpio_pulldown_dis(gpio_num_t) { return 0; }
esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause() { return s_cause; }
int esp_sleep_enable_ext0_wakeup(gpio_num_t pin, int level) {
    CHECK(pin == GPIO_NUM_0);
    s_button_wakes = true;
    s_wake_level = level;
    return 0;
}
void esp_deep_sleep_start() { throw Asleep(); }
int esp_wifi_stop() { return 0; }
static bool s_bluetooth_chip = true;
void BluetoothDriver_CutPower() { s_bluetooth_chip = false; }
void vTaskDelay(uint32_t ticks) {
    s_ms += ticks;
    if (s_ms > 3600000) {
        throw StillAwake();
    }
}
void BAT_Init() {}
float BAT_Get_Volts() { return 3.3f; }
void SD_End() {}

// Shuts down after a start that the button caused or not, with the button held for this long. True if it sleeps
static bool Sleep(bool after_button_wake, uint32_t held_ms) {
    s_rtc_pin = after_button_wake;
    s_cause = after_button_wake ? ESP_SLEEP_WAKEUP_EXT0 : ESP_SLEEP_WAKEUP_UNDEFINED;
    s_ms = 0;
    s_held_until = held_ms;
    s_button_wakes = false;
    s_wake_level = -1;
    try {
        PowerBoard_DeepSleep();
    } catch (const Asleep&) {
        return true;
    } catch (const StillAwake&) {
        return false;
    }
}

static void It_sleeps_at_once_and_the_button_wakes_it() {
    for (bool after_button_wake : {false, true}) {
        CHECK(Sleep(after_button_wake, 0));
        CHECK(s_ms == 0 && s_button_wakes && s_wake_level == 0);
        CHECK(!s_bluetooth_chip);  // It would empty the battery
    }
    CHECK(PowerBoard_WokeByButton());
}

static void It_waits_for_the_button_to_be_let_go() {
    for (bool after_button_wake : {false, true}) {
        CHECK(Sleep(after_button_wake, 3000));
        CHECK(s_ms >= 3000 && s_ms < 3200 && s_button_wakes && s_wake_level == 0);
    }
}

static void A_button_that_stays_low_does_not_keep_it_awake() {
    for (bool after_button_wake : {false, true}) {
        CHECK(Sleep(after_button_wake, UINT32_MAX));
        CHECK(s_ms <= 15000);
        CHECK(!s_button_wakes);  // Or it would wake at once, over and over
    }
}

int main() {
#define RUN(test) (printf("%s\n", #test), test())
    RUN(It_sleeps_at_once_and_the_button_wakes_it);
    RUN(It_waits_for_the_button_to_be_let_go);
    RUN(A_button_that_stays_low_does_not_keep_it_awake);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
