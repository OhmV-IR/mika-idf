// The part of InputService that decides what kind of press it was. For InputService.cpp only.
// Uses only standard C++, and is told what time it is, so tests/ can run it on a PC.
#pragma once
#include <chrono>
#include <optional>

#include "Events.h"

using ButtonTime = std::chrono::steady_clock::time_point;

// Removes contact bounce: the contacts of a button open and close a few times when it is pressed or released
class Debouncer {
    public:
        // Call it every few milliseconds with what the pin reads now. True while the button is down
        bool Update(bool reads_down, ButtonTime now);

    private:
        bool down = false;
        bool changing = false;  // The last read differed from `down`
        ButtonTime changing_since;
};

// Tells single, double and long presses apart. Each button needs its own
class PressDetector {
    public:
        // Call it every few milliseconds, without contact bounce. Returns each press once, as soon as it is clear which
        // kind it is: a long press while the button is still down, a double press when it goes down for the second time,
        // and a single press once it is too late for a second one
        std::optional<PressKind> Update(bool down, ButtonTime now);

    private:
        enum class State : uint8_t {
            UP,
            FIRST_PRESS,
            BETWEEN,  // Released after a short press, and a second one can still follow
            DONE,     // Already returned this press, and waits for the release
        };

        State state = State::UP;
        ButtonTime since;  // When this state started
};
