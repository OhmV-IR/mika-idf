/**
 * The display's backlight: its brightness, and the idle timer that dims the screen, turns it off and wakes it.
 *
 * The screen is active, dimmed or off. It dims after SETTING_DIM_AFTER seconds without use and turns off after
 * SETTING_OFF_AFTER, both counted from the last use. EVENT_SCREEN tells when that changes. The music, the services and
 * the UI task keep running while it is dimmed or off.
 *
 * To change the brightness or the times, only Set the setting. It is applied at once, also while a slider moves.
 *
 * These functions are quick and safe from any task, but not from an interrupt.
 */
#pragma once
#include <chrono>
#include <cstdint>

// Why the screen is kept awake. Add yours before AWAKE_REASON_COUNT
enum AwakeReason : uint8_t {
    AWAKE_RINGING,
    AWAKE_TYPING,
    AWAKE_UPLOADING,
    AWAKE_SETTING_UP,
    AWAKE_RELAXING,
    AWAKE_REASON_COUNT
};

// Turns the backlight on and starts the idle timer. If it fails, the screen just stays on, if possible.
bool Display_Start();

// Something used the device or needs to be seen, such as a button press, an alarm or a warning. Makes the screen active
// and starts the idle time again. True if the screen was dimmed or off. A button must then ignore the rest of that
// press, so that it does nothing but wake the screen.
bool Display_Wake();

// Turns the screen off now, also while something keeps it awake. Only Display_Wake or a new touch turns it on again.
void Display_TurnOff();

// Stops an active screen from dimming and turning off for this long from now, and then the idle time starts again. It
// does not wake the screen: call Display_Wake too if it must be seen.
//
// This is also how to hold off the screensaver, which appears when the screen dims. One that is already there stays
// until the screen wakes, so what must be seen, such as a ringing alarm, calls Display_Wake.
//
// The limit is 15 minutes, so that a feature that never lets go cannot drain the battery. One that needs longer calls
// this again now and then, which replaces its earlier time. Zero lets go. Each reason is separate, so when one lets go,
// the others still keep the screen awake.
void Display_KeepAwake(AwakeReason reason, std::chrono::seconds time);

// For UiTask.cpp, which calls it each time it reads the touch panel. False if the screen's content must not notice this
// touch, or its end: it woke the screen, or the finger was there when the screen dimmed or turned off. That lasts until
// the finger is lifted, which also does not wake the screen.
bool Display_Touch(bool pressed);
