/**
 * From local time to UTC, across changes to and from daylight saving. mktime leaves open what it does with a time that
 * the local clock shows twice or never, so it is not used.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <algorithm>
#include <cstdint>
#include <ctime>
#include <optional>

// `wall` is what the local clock shows, in seconds since 1970 as if it were UTC. `ahead(utc)` is how many seconds local
// time is ahead of UTC at a moment.
//
// A time that the clock shows twice, as when daylight saving ends, means the one of the two that is closer to `near`,
// which is the time now if that is known, and otherwise the first. A time that it never shows, as when daylight saving
// starts, counts as if the clock had not been put forward yet: 2:30 then shows as 3:30.
template <typename Ahead>
time_t LocalTime_ToUtc(int64_t wall, Ahead ahead, std::optional<time_t> near) {
    static constexpr int64_t DAY = 24 * 60 * 60;
    // What the clock is ahead a day before and after, which is the same unless it changes in between
    const int64_t before = ahead(static_cast<time_t>(wall - DAY));
    const int64_t after = ahead(static_cast<time_t>(wall + DAY));
    const time_t first = static_cast<time_t>(wall - std::max(before, after));
    const time_t second = static_cast<time_t>(wall - std::min(before, after));
    const bool first_shows_it = static_cast<int64_t>(first) + ahead(first) == wall;
    const bool second_shows_it = static_cast<int64_t>(second) + ahead(second) == wall;
    if (first_shows_it && second_shows_it) {
        return near && second - *near < *near - first ? second : first;
    }
    if (first_shows_it) {
        return first;
    }
    return second_shows_it ? second : static_cast<time_t>(wall - before);
}
