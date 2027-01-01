/**
 * What is remembered about moods, when that means that the device asks, and how it is saved. For MoodService.cpp and its
 * tests only, everything else uses MoodService.h.
 *
 * Only the last day that was asked or skipped is kept, and any other day may ask, also an earlier one: after a clock that
 * was far ahead is put right, it asks as usual. A day that has a mood is not asked.
 *
 * Each day of local time has at most one mood, and choosing again replaces it. The last MOST_MOODS days with one are kept.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include "MoodService.h"

class MoodLog {
    public:
        using Day = std::chrono::sys_days;

        struct Now {  // Local time
            Day day;
            int hour;  // 0 to 23
        };
        static constexpr int ASK_FROM_HOUR = CONFIG_MIKA_MOOD_FROM_HOUR;

        // The screen woke. `now` is empty while the time is unknown, and `busy` means that nothing may be interrupted.
        // True if the device must ask now. Today then counts as asked, and there is something new to save
        bool Ask(const std::optional<Now>& now, bool busy);

        // The user put off the question that Ask opened. That skips the day it was asked, not today: Monday's question can
        // be put off after midnight, and Tuesday evening asks again. So usually nothing changes. Only if the clock was put
        // back to an earlier day since, or nothing was ever asked, today counts instead. True if there is something new to
        // save
        bool Skip(const std::optional<Now>& now);

        // The mood of today. True if that is new, and there is something new to save
        bool Choose(Day today, Mood mood);
        std::optional<Mood> Of(Day day) const;
        const std::vector<MoodDay>& Days() const { return days; }  // Oldest first
        std::optional<MoodWeek> Week(const std::optional<Day>& today, int weeks_ago) const;  // See Mood_Week
        bool Clear();  // Every mood, but not which day was asked. True if there was any

        std::string Format() const;
        // Replaces everything. False, and nothing changes, if this is not a saved log, such as one from newer firmware
        bool Parse(const std::string& contents);

    private:
        std::optional<Day> asked;   // The last day that was asked or skipped
        std::vector<MoodDay> days;  // Oldest first
};
