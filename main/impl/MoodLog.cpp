#include "MoodLog.h"

#include <string_view>

#include "LocalDay.h"

static constexpr std::string_view HEADER = "mood 1";

bool MoodLog::Ask(const std::optional<Now>& now, bool busy) {
    if (busy || !now || now->hour < ASK_FROM_HOUR || asked == now->day) {
        return false;
    }
    // Ticket 1256: also return false here if today has a mood already, such as one saved before 18:00 from the app menu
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

// ---- Saving ----
// One thing on a line:
//     mood 1
//     asked 2026-12-26

std::string MoodLog::Format() const {
    std::string contents(HEADER);
    contents += '\n';
    if (asked) {
        contents += "asked " + LocalDay_Format(*asked) + '\n';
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
        }
    }
    if (!header) {
        return false;
    }
    *this = parsed;
    return true;
}
