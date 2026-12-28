// The part of the calendar service that uses ESP-IDF. For the calendar service only, everything else uses CalendarService.h.
// The tests have their own version.
#pragma once
#include <functional>
#include <string>
#include <string_view>

enum CalendarAnswer {
    CALENDAR_ANSWER_ALL,      // All of it was taken
    CALENDAR_ANSWER_REFUSED,  // The server does not know this link, or `take` returned false
    CALENDAR_ANSWER_NONE,     // No answer, or only a part of it
};

// Reads what the link leads to, over HTTPS, and gives it to `take` piece by piece. Takes up to a few minutes, and needs 8 KB
// of stack, which can be in PSRAM. The link is secret, so it is in no message in the log. `take` must not throw.
CalendarAnswer CalendarDriver_Read(const std::string& link, const std::function<bool(std::string_view)>& take);
