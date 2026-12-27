/**
 * The mood check-in: decides when the device asks "How is your day going", and keeps the answers, one for each day of
 * local time. "Mood" in docs/feature-design.md has the rules, and MoodLog.h how they are kept.
 *
 * It asks once a day, the first time the screen wakes after 18:00 local time. UiTask.cpp calls Mood_Ask at each wake, and
 * opens MoodAskedScreen if that returns true.
 *
 * What it remembers is in mood.txt, see Storage.h, so it survives restarts and `idf.py flash`. It never leaves the device,
 * and moods are not logged. EVENT_MOOD tells that something changed. A change works at once, and the mood task saves it.
 *
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 */
#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

constexpr size_t MOST_MOODS = 366;  // A year of days

enum Mood : uint8_t { MOOD_SAD, MOOD_NEUTRAL, MOOD_HAPPY };

struct MoodDay {
    std::chrono::sys_days day;  // Of local time, as LocalDay_Of gives it
    Mood mood;
};

// What the chart shows
struct MoodWeek {
    std::chrono::sys_days monday;
    std::array<std::optional<Mood>, 7> moods;  // From Monday to Sunday
    int days;      // How many of its days have begun. Those after them are in the future
    bool present;  // This week, so the last day that has begun is today
    bool earlier;  // A day before this week has a mood
};

bool Mood_Start();

// The screen woke. True if the question must open now, and then today counts as asked. `ui_busy`: the user is typing, or a
// message, the low battery screen or a relax session is open. The service itself knows of ringing and uploads, SETTING_ASK_MOOD and the
// time. When it is false, nothing is remembered, so the next wake can ask.
bool Mood_Ask(bool ui_busy);

// The user put off the question that Mood_Ask opened. Skips the day it was asked, also if it is after midnight by now
void Mood_Skip();

// Makes this the mood of today, also if today had another one. No other day can be changed. False, and nothing changes,
// while the date is unknown, or in the first moment after the start, when the saved moods are still being read
bool Mood_Choose(Mood mood);

// Empty if today has none, or while the date is unknown
std::optional<Mood> Mood_Today();

// The days that have a mood, oldest first, and at most the last MOST_MOODS. While the clock was wrong, a day after today
// can have got one
std::vector<MoodDay> Mood_Days();

// If any day has a mood, so that there is something to see in the chart
bool Mood_HasHistory();

// The present week, or the one so many weeks before it. Empty if no day in it or before it has a mood, except for the present
// week. While the date is unknown, it counts from the last day that has a mood, and no week is the present one
std::optional<MoodWeek> Mood_Week(int weeks_ago);

// Erases the moods of all days, also from a saved file that could not be read
void Mood_Clear();
