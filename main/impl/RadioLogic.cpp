#include "RadioLogic.h"

#include <iterator>

void RadioLogic::Start(bool wifi, Time now) {
    retries = 0;
    has_played = false;
    if (wifi) {
        Attempt(now);
    } else {
        phase = Phase::NO_WIFI;
        deadline = now + WIFI_AT_START_TIME;
    }
}

void RadioLogic::Attempt(Time now) {
    phase = Phase::ATTEMPT;
    deadline = now + ATTEMPT_TIME;
}

void RadioLogic::Playing(uint32_t received, Time now) {
    phase = Phase::PLAYING;
    last_received = received;
    last_sound = now;
    playing_since = now;
    has_played = true;
}

RadioLogic::Action RadioLogic::Attempt_Failed(uint32_t received, Time now) {
    if (retries == std::size(RETRY_DELAYS)) {
        phase = Phase::FAILED;
        failure = RADIO_UNAVAILABLE;
        return GIVE_UP;
    }
    phase = Phase::RETRY_WAIT;
    deadline = now + RETRY_DELAYS[retries++];
    last_received = received;
    return NOTHING;
}

RadioLogic::Action RadioLogic::Update(const Input& input, Time now) {
    if (phase == Phase::STOPPED || phase == Phase::FAILED) {
        return NOTHING;
    }
    if (!input.wifi) {
        // Tries are not used up while there is nothing to try. Sound that is buffered goes on playing
        if (phase != Phase::NO_WIFI) {
            phase = Phase::NO_WIFI;
            deadline = now + (has_played ? WIFI_LOST_TIME : WIFI_AT_START_TIME);
        } else if (now >= deadline) {
            phase = Phase::FAILED;
            failure = RADIO_NO_WIFI;
            return GIVE_UP;
        }
        return NOTHING;
    }

    const uint32_t received = input.opened ? input.received : 0;
    const bool ended = input.opened && input.ended;
    switch (phase) {
        case Phase::NO_WIFI:
            retries = 0;
            Attempt(now);
            return CONNECT;
        case Phase::ATTEMPT:
            if (received > 0) {
                Playing(received, now);
            } else if (ended || now >= deadline) {
                return Attempt_Failed(received, now);
            }
            break;
        case Phase::PLAYING:
            if (ended) {
                return Attempt_Failed(received, now);
            }
            if (received != last_received) {
                last_received = received;
                last_sound = now;
                if (now - playing_since >= STEADY_TIME) {
                    retries = 0;
                }
            } else if (now - last_sound >= STALL_TIME) {
                return Attempt_Failed(received, now);
            }
            break;
        case Phase::RETRY_WAIT:
            if (!ended && received != 0 && received != last_received) {
                Playing(received, now);  // The same connection got going again by itself
            } else if (now >= deadline) {
                Attempt(now);
                return CONNECT;
            }
            break;
        default:
            break;
    }
    return NOTHING;
}

RadioState RadioLogic::State() const {
    switch (phase) {
        case Phase::STOPPED:
            return RADIO_STOPPED;
        case Phase::PLAYING:
            return RADIO_PLAYING;
        case Phase::FAILED:
            return RADIO_FAILED;
        default:
            return RADIO_CONNECTING;
    }
}
