// The part of DisplayService that decides. For DisplayService.cpp only, everything else uses DisplayService.h.
// Uses only standard C++, and is told what time it is, so tests/ can run it on a PC.
#pragma once
#include <chrono>
#include <cstdint>

#include "DisplayService.h"
#include "Events.h"

// Decides when the screen is active, dimmed or off. Not safe from several tasks at once.
class IdleTimer {
    public:
        using Time = std::chrono::steady_clock::time_point;  // Counts from startup, in 64 bits, so it never wraps around

        ScreenState State() const { return state; }

        // Dims the screen or turns it off if it is time to. If off_after is the shortest, it turns off without dimming.
        void Update(std::chrono::seconds dim_after, std::chrono::seconds off_after, Time now);

        // See the functions with these names in DisplayService.h
        bool Wake(Time now);
        void TurnOff();
        void KeepAwake(AwakeReason reason, std::chrono::seconds time, Time now);
        bool Touch(bool pressed, Time now);

    private:
        enum class Finger : uint8_t {
            NONE,
            USING,    // Its touch goes to the screen's content
            IGNORED,  // It woke the screen, or was there when the screen dimmed or turned off
        };

        void Leave_Active(ScreenState new_state);

        ScreenState state = SCREEN_ACTIVE;
        Finger finger = Finger::NONE;
        int missed_reads = 0;  // How many in a row saw no finger, since one was there
        Time missed_since;
        Time last_use;
        Time awake_until[AWAKE_REASON_COUNT];
};

// How bright the screen should look in this state, in percent. Dimmed is never brighter than the brightness setting.
float Screen_Level(ScreenState state, int32_t brightness);

// How long the backlight must be on for the screen to look this bright, as a part of full_on. Eyes notice small changes
// in dark light and not in bright light, so half as bright to the eye is only 18% of the light.
uint32_t Screen_Duty(float level, uint32_t full_on);
