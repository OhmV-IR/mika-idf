// Decides when the radio connects, tries again and gives up. For RadioService.cpp, everything else uses RadioService.h.
// Uses only standard C++, so tests/ can run it on a PC.
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>

#include "Events.h"

class RadioLogic {
    public:
        using Time = std::chrono::steady_clock::time_point;

        static constexpr std::chrono::seconds ATTEMPT_TIME{20};         // From connecting until there must be sound
        static constexpr std::chrono::seconds STALL_TIME{10};           // Without sound, before it counts as a dropout
        static constexpr std::chrono::seconds STEADY_TIME{30};          // Of sound, after which the tries count anew
        static constexpr std::chrono::seconds WIFI_AT_START_TIME{20};   // For Wi-Fi to connect, if it never played
        static constexpr std::chrono::seconds WIFI_LOST_TIME{180};      // For Wi-Fi to come back, if it did
        static constexpr std::chrono::seconds RETRY_DELAYS[] = {std::chrono::seconds(1), std::chrono::seconds(3),
                                                                std::chrono::seconds(6), std::chrono::seconds(12)};

        struct Input {
            bool wifi;          // Connected to a network
            bool opened;        // The last connection that was asked for has started. Otherwise ignore the next two
            bool ended;         // It failed, or its stream ended
            uint32_t received;  // Counts up from 0 while its sound arrives
        };

        enum Action : uint8_t {
            NOTHING,
            CONNECT,  // Connect to the station again
            GIVE_UP,  // See Failure
        };

        // The user chose a station. The caller connects to it at once, if there is Wi-Fi.
        void Start(bool wifi, Time now);
        void Stop() { phase = Phase::STOPPED; }

        // Call it often, for example every 200 ms
        Action Update(const Input& input, Time now);

        RadioState State() const;
        RadioFailure Failure() const { return failure; }  // Only if the state is RADIO_FAILED

    private:
        enum class Phase : uint8_t { STOPPED, NO_WIFI, ATTEMPT, PLAYING, RETRY_WAIT, FAILED };

        void Attempt(Time now);
        void Playing(uint32_t received, Time now);
        Action Attempt_Failed(uint32_t received, Time now);

        Phase phase = Phase::STOPPED;
        RadioFailure failure = RADIO_UNAVAILABLE;
        Time deadline = {};
        Time playing_since = {};
        Time last_sound = {};
        uint32_t last_received = 0;
        size_t retries = 0;
        bool has_played = false;  // Since the user chose the station
};
