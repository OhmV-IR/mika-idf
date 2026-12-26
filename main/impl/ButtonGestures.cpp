#include "ButtonGestures.h"

using std::chrono::milliseconds;

// Longer than contacts bounce, and shorter than the quickest press
static constexpr milliseconds SETTLED_FOR(25);

static constexpr milliseconds LONG_PRESS(600);

// From the release to the second press. A single press is noticed this much later, because a second one could follow
static constexpr milliseconds DOUBLE_WITHIN(350);

bool Debouncer::Update(bool reads_down, ButtonTime now) {
    if (reads_down == down) {
        changing = false;
    } else if (!changing) {
        changing = true;
        changing_since = now;
    } else if (now - changing_since >= SETTLED_FOR) {
        down = reads_down;
        changing = false;
    }
    return down;
}

std::optional<PressKind> PressDetector::Update(bool down, ButtonTime now) {
    switch (state) {
        case State::UP:
            if (down) {
                state = State::FIRST_PRESS;
                since = now;
            }
            break;
        case State::FIRST_PRESS:
            if (!down) {
                state = State::BETWEEN;
                since = now;
            } else if (now - since >= LONG_PRESS) {
                state = State::DONE;
                return PRESS_LONG;
            }
            break;
        case State::BETWEEN:
            if (now - since >= DOUBLE_WITHIN) {
                state = State::UP;  // If it is down again, the next call starts a new press
                return PRESS_SINGLE;
            }
            if (down) {
                state = State::DONE;
                return PRESS_DOUBLE;
            }
            break;
        case State::DONE:
            if (!down) {
                state = State::UP;
            }
            break;
    }
    return std::nullopt;
}
