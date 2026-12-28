// The calendar for the tests of the upload page, without the service. A link with "bad" in it does not work, and any other is
// read the third time that somebody asks.
#include "CalendarLogic.h"
#include "CalendarService.h"

static std::string s_link;
static int s_asked = 0;

CalendarInfo Calendar_Get() {
    CalendarInfo info = {};
    if (!s_link.empty()) {
        info.state = ++s_asked < 3                            ? CALENDAR_LOADING
                     : s_link.find("bad") != std::string::npos ? CALENDAR_BAD_LINK
                                                               : CALENDAR_READY;
    }
    return info;
}

const char* Calendar_SetLink(std::string_view typed) {
    std::string link;
    const char* const problem = Calendar_CleanLink(typed, &link);
    if (problem == nullptr) {
        s_link = link;
        s_asked = 0;
    }
    return problem;
}

void Calendar_RemoveLink() {
    s_link.clear();
}

std::string Calendar_Host() {
    return Calendar_HostOf(s_link);
}
