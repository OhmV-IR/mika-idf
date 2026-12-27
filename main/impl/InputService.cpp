#include "InputService.h"

#include <chrono>
#include <cstdio>
#include <iterator>
#include <thread>

#include "driver/gpio.h"

#include "ButtonGestures.h"
#include "DisplayService.h"
#include "Events.h"
#include "Services.h"

static constexpr std::chrono::milliseconds READ_PERIOD(5);
static constexpr gpio_num_t BOOT_PIN = GPIO_NUM_0;  // Low while the button is down

struct ButtonInput {
    const char* name;
    bool (*start)();    // Sets up the pin. False if that failed
    bool (*is_down)();  // Reads the pin
};

static bool Boot_Start() {
    gpio_config_t config = {};
    config.pin_bit_mask = 1ULL << BOOT_PIN;
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    return gpio_config(&config) == ESP_OK;
}

static bool Boot_IsDown() {
    return gpio_get_level(BOOT_PIN) == 0;
}

// One line for each Button in Events.h, in the same order. What its presses do goes in Act, or in a receiver of the event
static constexpr ButtonInput BUTTONS[] = {
    {"BOOT", Boot_Start, Boot_IsDown},
};
static_assert(std::size(BUTTONS) == BUTTON_COUNT, "Each Button in Events.h needs a line in BUTTONS");

struct ButtonState {
    Debouncer debouncer;
    PressDetector detector;
    bool down = false;
    bool ignored = false;  // This press woke the screen
    bool ringing = false;  // Something was ringing when it went down
    unsigned count[PRESS_KIND_COUNT] = {};
};

static bool Rings() {
    Event event;
    return Events_Latest(EVENT_ALARM, &event) && (event.alarm.alarm || event.alarm.timer);
}

// What a press does by itself, without a receiver of its event. While something rings, every press only ends that
static void Act(const ButtonPress& press) {
    if (press.button == BUTTON_BOOT && press.kind == PRESS_LONG && !press.ringing) {
        Display_TurnOff();  // It is on now: if it was not, this press woke it and is ignored
    }
}

static void Log(const ButtonPress& press, unsigned count) {
    static constexpr const char* KINDS[] = {"single", "double", "long"};
    static_assert(std::size(KINDS) == PRESS_KIND_COUNT);
    printf("Button %s: %s press, number %u since startup\n", BUTTONS[press.button].name, KINDS[press.kind], count);
}

static void Read_Button(Button button, ButtonState& state) {
    const auto now = std::chrono::steady_clock::now();
    const bool was_down = state.down;
    state.down = state.debouncer.Update(BUTTONS[button].is_down(), now);
    if (state.down && !was_down) {
        state.ringing = Rings();
        state.ignored = Display_Wake() && !state.ringing;  // A press must end the ringing, whatever the screen shows
        if (state.ignored) {
            printf("Button %s: only woke the screen\n", BUTTONS[button].name);
        }
    }

    const std::optional<PressKind> kind = state.detector.Update(state.down && !state.ignored, now);
    if (kind) {
        Event event = {EVENT_BUTTON, {}};
        event.button = {button, *kind, state.ringing};
        Act(event.button);
        Events_Publish(event);
        Log(event.button, ++state.count[*kind]);
    }
}

static void Input_Run() {
    static ButtonState states[BUTTON_COUNT];
    while (true) {
        for (int button = 0; button < BUTTON_COUNT; button++) {
            Read_Button((Button)button, states[button]);
        }
        std::this_thread::sleep_for(READ_PERIOD);
    }
}

bool Input_Start() {
    for (const ButtonInput& button : BUTTONS) {
        if (!button.start()) {
            return false;
        }
    }
    // Above the other services, so that a busy one does not hide a quick press. It needs very little time
    return Service_StartTask("Input", Input_Run, 4096, 6);
}
