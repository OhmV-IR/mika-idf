#include "ScreenLogic.h"

#include <algorithm>
#include <cmath>

static constexpr std::chrono::minutes LONGEST_AWAKE(15);

// The touch panel can miss a finger for a moment. Without this, the rest of a touch would then count as a new one, and
// wake the screen or press something
static constexpr std::chrono::milliseconds LIFTED_FOR(100);

static constexpr float DIMMED_PART = 0.3f;
static constexpr float DIMMED_LOWEST = 5;  // Percent. The lowest that can be read, as for SETTING_BRIGHTNESS

void IdleTimer::Update(std::chrono::seconds dim_after, std::chrono::seconds off_after, Time now) {
    Time idle_since = last_use;
    for (Time until : awake_until) {
        idle_since = std::max(idle_since, until);
    }
    const Time::duration idle = now - idle_since;  // Negative while something keeps the screen awake
    if (idle >= off_after) {
        Leave_Active(SCREEN_OFF);
    } else if (idle >= dim_after && state == SCREEN_ACTIVE) {
        Leave_Active(SCREEN_DIMMED);
    }
}

void IdleTimer::Leave_Active(ScreenState new_state) {
    state = new_state;
    if (finger != Finger::NONE) {
        finger = Finger::IGNORED;
    }
}

bool IdleTimer::Wake(Time now) {
    const bool woke = state != SCREEN_ACTIVE;
    state = SCREEN_ACTIVE;
    last_use = now;
    return woke;
}

void IdleTimer::TurnOff() {
    Leave_Active(SCREEN_OFF);
}

void IdleTimer::KeepAwake(AwakeReason reason, std::chrono::seconds time, Time now) {
    Time& until = awake_until[reason];
    if (time > std::chrono::seconds(0)) {
        until = now + std::min<Time::duration>(time, LONGEST_AWAKE);
    } else {
        until = std::min(until, now);  // Letting go again changes nothing
    }
}

bool IdleTimer::Touch(bool pressed, Time now) {
    if (pressed) {
        lifting = false;
        if (finger == Finger::NONE) {
            finger = Wake(now) ? Finger::IGNORED : Finger::USING;
        } else if (state == SCREEN_ACTIVE) {  // A finger that was there when the screen turned off leaves it off
            last_use = now;
        }
    } else if (!lifting) {
        lifting = true;
        lifting_since = now;
    } else if (now - lifting_since >= LIFTED_FOR) {
        finger = Finger::NONE;
    }
    return finger != Finger::IGNORED;
}

float Screen_Level(ScreenState state, int32_t brightness) {
    const float set = (float)brightness;
    switch (state) {
        case SCREEN_OFF:
            return 0;
        case SCREEN_DIMMED:
            return std::min(set, std::max(set * DIMMED_PART, DIMMED_LOWEST));
        default:
            return set;
    }
}

uint32_t Screen_Duty(float level, uint32_t full_on) {
    // CIE 1931 lightness, the standard for how bright an amount of light looks
    const float light = level <= 8 ? level / 903.3f : std::pow((level + 16) / 116, 3.0f);
    return (uint32_t)std::lround(light * (float)full_on);
}
