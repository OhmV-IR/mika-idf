#include "CalendarLogic.h"

#include <algorithm>
#include <chrono>

#include "LocalDay.h"

using std::chrono::sys_days;

static constexpr int64_t DAY = 24 * 60 * 60;
static constexpr size_t LONGEST_LINK = 1000;

// ---- The link ----

static bool Starts_With(std::string_view text, std::string_view start) {
    return text.size() >= start.size() && std::equal(start.begin(), start.end(), text.begin(), [](char a, char b) {
               return a == (b >= 'A' && b <= 'Z' ? static_cast<char>(b - 'A' + 'a') : b);
           });
}

static bool Is_Host_Letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
}

const char* Calendar_CleanLink(std::string_view typed, std::string* link) {
    static constexpr std::string_view SPACES = " \t\r\n";
    const size_t first = typed.find_first_not_of(SPACES);
    if (first == std::string_view::npos) {
        return "Paste the private link of your calendar.";
    }
    typed = typed.substr(first, typed.find_last_not_of(SPACES) - first + 1);
    if (Starts_With(typed, "https://")) {
        typed.remove_prefix(8);
    } else if (Starts_With(typed, "webcal://")) {
        typed.remove_prefix(9);  // The same link, for calendar apps
    } else {
        return "The link must start with https://.";
    }
    if (typed.size() > LONGEST_LINK) {
        return "The link is too long.";
    }
    if (std::any_of(typed.begin(), typed.end(), [](char c) { return c <= ' ' || c > '~' || c == '"' || c == '<' || c == '>'; })) {
        return "The link has characters that cannot be used. Copy all of it again.";
    }
    typed = typed.substr(0, typed.find('#'));
    const size_t end = std::min(typed.find_first_of("/?"), typed.size());
    const std::string_view host = typed.substr(0, end);
    if (host.empty() || !std::all_of(host.begin(), host.end(), Is_Host_Letter) || host.find('.') == std::string_view::npos ||
        end + 1 >= typed.size()) {
        return "This is not the link of a calendar. Copy all of it again.";
    }
    const std::string_view path = typed.substr(0, typed.find('?'));
    if (path.ends_with(".html") || path.ends_with(".htm")) {
        return "This link is for a browser. Copy the one that ends in .ics.";
    }
    link->assign("https://");
    link->append(typed);
    return nullptr;
}

std::string Calendar_HostOf(const std::string& link) {
    const size_t start = link.find("://");
    if (start == std::string::npos) {
        return "";
    }
    return link.substr(start + 3, link.find_first_of("/?", start + 3) - start - 3);
}

// ---- What to show ----

void Calendar_Choose(const PsramVector<CalendarEvent>& events, time_t now, const std::function<struct tm(time_t)>& to_local,
                     CalendarInfo* info) {
    const sys_days today = LocalDay_Of(to_local(now));
    const CalendarEvent* begun = nullptr;
    const CalendarEvent* next = nullptr;
    const CalendarEvent* whole_day = nullptr;
    const CalendarEvent* later = nullptr;
    sys_days later_day;
    int whole_days = 0;
    for (const CalendarEvent& event : events) {
        // One of a day or longer that has begun is not something to be at right now, such as a trip
        const bool lasts = event.all_day || (event.start <= now && event.end - event.start >= DAY);
        const sys_days starts = event.all_day ? sys_days(std::chrono::days(event.start / DAY))
                                              : LocalDay_Of(to_local(static_cast<time_t>(event.start)));
        if (lasts && starts <= today) {
            if (event.all_day ? today < sys_days(std::chrono::days(event.end / DAY)) : now < event.end) {
                whole_days++;
                // The shortest is the most about today: a birthday, and not the holidays that it is in
                if (whole_day == nullptr || event.end - event.start < whole_day->end - whole_day->start) {
                    whole_day = &event;
                }
            }
        } else if (starts > today) {
            // On its day, one with a time comes before one without
            if (later == nullptr || starts < later_day || (starts == later_day && later->all_day && !event.all_day)) {
                later = &event;
                later_day = starts;
            }
        } else if (event.start <= now) {
            if (now < event.end) {
                begun = &event;  // The one that began last
            }
        } else if (next == nullptr) {
            next = &event;
        }
    }
    const CalendarEvent* const event = begun != nullptr ? begun : next != nullptr ? next : whole_day;
    const CalendarEvent* const then = begun != nullptr ? next : event == nullptr ? later : nullptr;
    info->show = begun != nullptr  ? CALENDAR_NOW
                 : next != nullptr ? CALENDAR_NEXT
                 : event != nullptr ? CALENDAR_WHOLE_DAY
                                    : CALENDAR_NOTHING_TODAY;
    info->now = now;
    info->event = event != nullptr ? *event : CalendarEvent{};
    info->has_then = then != nullptr;
    info->then = then != nullptr ? *then : CalendarEvent{};
    info->whole_days = whole_days;
}
