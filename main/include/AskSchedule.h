// When a service asks something on the internet again: every half hour, and after a failure sooner. For WeatherService.cpp
// and CalendarService.cpp. Uses only standard C++, so tests/ can run it on a PC.
#pragma once
#include <chrono>
#include <cstdint>
#include <ratio>

#ifndef ASK_MINUTE_MS
#define ASK_MINUTE_MS 60000  // The tests have shorter ones
#endif
using AskMinutes = std::chrono::duration<int64_t, std::ratio<ASK_MINUTE_MS, 1000>>;

class AskSchedule {
    public:
        using Time = std::chrono::steady_clock::time_point;

        static constexpr AskMinutes AGAIN_AFTER{30};
        static constexpr AskMinutes FIRST_RETRY{1};  // After a failure, then twice as long each time
        static constexpr AskMinutes LONGEST_RETRY{30};

        // When to ask next. At once after the start
        Time Due() const { return due; }

        void AskNow(Time now) {
            due = now;
            retry = FIRST_RETRY;
        }

        // `watched`: the user is waiting for it, so it is tried again after the shortest time
        void Finished(bool worked, bool watched, Time now) {
            if (worked) {
                due = now + AGAIN_AFTER;
                retry = FIRST_RETRY;
            } else if (watched) {
                due = now + FIRST_RETRY;
                retry = FIRST_RETRY;
            } else {
                due = now + retry;
                retry = retry * 2 < LONGEST_RETRY ? retry * 2 : LONGEST_RETRY;
            }
            failed = !worked;
        }

        bool Failed() const { return failed; }  // The last time

    private:
        Time due = {};
        AskMinutes retry = FIRST_RETRY;
        bool failed = false;
};
