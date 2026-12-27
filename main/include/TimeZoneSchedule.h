// When the time zone is looked up. For TimeZoneService.cpp and its tests only.
#pragma once
#include <algorithm>
#include <chrono>

class TimeZoneSchedule {
    public:
        using Time = std::chrono::steady_clock::time_point;

        static constexpr std::chrono::minutes AGAIN_AFTER{24 * 60};  // A zone seldom changes
        static constexpr std::chrono::minutes FIRST_RETRY{1};        // After a lookup failed, then twice as long each time
        static constexpr std::chrono::minutes LONGEST_RETRY{60};

        // When the next lookup is due. At once after the start
        Time Due() const { return due; }

        void LookUpNow(Time now) {
            due = now;
            retry = FIRST_RETRY;
        }

        void Finished(bool found, Time now) {
            if (found) {
                due = now + AGAIN_AFTER;
                retry = FIRST_RETRY;
            } else {
                due = now + retry;
                retry = std::min(retry * 2, LONGEST_RETRY);
            }
        }

    private:
        Time due = {};
        std::chrono::minutes retry = FIRST_RETRY;
};
