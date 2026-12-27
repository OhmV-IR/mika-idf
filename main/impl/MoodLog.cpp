#include "MoodLog.h"

#include <algorithm>
#include <string_view>
#include <utility>

#include "LocalDay.h"

static constexpr std::string_view HEADER = "mood 1";

// In the order of Mood
static constexpr std::string_view NAMES[] = {"sad", "neutral", "happy"};

bool MoodLog::Ask(const std::optional<Now>& now, bool busy) {
    // Today can have a mood already, such as one chosen before 18:00 from the app menu
    if (busy || !now || now->hour < ASK_FROM_HOUR || asked == now->day || Of(now->day)) {
        return false;
    }
    asked = now->day;
    return true;
}

bool MoodLog::Skip(const std::optional<Now>& now) {
    // The day of the question counts since it opened. It is not in the future, unless the clock was put back since
    if (!now || (asked && *asked <= now->day)) {
        return false;
    }
    asked = now->day;
    return true;
}

static bool Is_Before(const MoodDay& entry, MoodLog::Day day) {
    return entry.day < day;
}

bool MoodLog::Choose(Day today, Mood mood) {
    const auto place = std::lower_bound(days.begin(), days.end(), today, Is_Before);
    if (place != days.end() && place->day == today) {
        const bool changed = place->mood != mood;
        place->mood = mood;
        return changed;
    }
    const bool is_oldest = place == days.begin();
    days.insert(place, {today, mood});
    if (days.size() > MOST_MOODS) {
        // The clock can be behind the other days, and what was just chosen must not be the one that goes
        days.erase(days.begin() + (is_oldest ? 1 : 0));
    }
    return true;
}

std::optional<Mood> MoodLog::Of(Day day) const {
    const auto place = std::lower_bound(days.begin(), days.end(), day, Is_Before);
    return place != days.end() && place->day == day ? std::optional<Mood>(place->mood) : std::nullopt;
}

std::optional<MoodWeek> MoodLog::Week(const std::optional<Day>& today, int weeks_ago) const {
    if (weeks_ago < 0 || (!today && days.empty())) {
        return std::nullopt;
    }
    const Day newest = today ? *today : days.back().day;
    const Day this_monday = newest - (std::chrono::weekday(newest) - std::chrono::Monday);
    MoodWeek week = {};
    week.monday = this_monday - std::chrono::weeks(weeks_ago);
    if (weeks_ago > 0 && (days.empty() || days.front().day >= week.monday + std::chrono::weeks(1))) {
        return std::nullopt;
    }
    week.present = today && weeks_ago == 0;
    week.earlier = !days.empty() && days.front().day < week.monday;
    week.days = std::min<int>((newest - week.monday).count() + 1, 7);
    for (int i = 0; i < week.days; i++) {
        week.moods[i] = Of(week.monday + std::chrono::days(i));
    }
    return week;
}

bool MoodLog::Clear() {
    const bool any = !days.empty();
    days.clear();
    return any;
}

// ---- Saving ----
// One thing on a line, and the days oldest first:
//     mood 1
//     asked 2026-12-26
//     day 2026-12-25 happy

std::string MoodLog::Format() const {
    std::string contents(HEADER);
    contents += '\n';
    if (asked) {
        contents += "asked " + LocalDay_Format(*asked) + '\n';
    }
    for (const MoodDay& entry : days) {
        contents += "day " + LocalDay_Format(entry.day) + ' ';
        contents += NAMES[entry.mood];
        contents += '\n';
    }
    return contents;
}

bool MoodLog::Parse(const std::string& contents) {
    MoodLog parsed;
    bool header = false;
    for (size_t start = 0; start < contents.size();) {
        size_t end = contents.find('\n', start);
        if (end == std::string::npos) {
            end = contents.size();
        }
        const std::string_view line = std::string_view(contents).substr(start, end - start);
        start = end + 1;
        if (!header) {
            if (line != HEADER) {
                return false;
            }
            header = true;
        } else if (line.starts_with("asked ")) {
            parsed.asked = LocalDay_Parse(line.substr(6));
        } else if (line.starts_with("day ") && line.size() > 15) {  // Up to the name of the mood
            const std::optional<Day> day = LocalDay_Parse(line.substr(4, 10));
            const auto name = std::find(std::begin(NAMES), std::end(NAMES), line.substr(15));
            if (day && line[14] == ' ' && name != std::end(NAMES)) {
                parsed.Choose(*day, static_cast<Mood>(name - std::begin(NAMES)));
            }
        }
    }
    if (!header) {
        return false;
    }
    *this = std::move(parsed);
    return true;
}
