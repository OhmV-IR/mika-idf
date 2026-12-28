// The link of a calendar, and which of its events to show. For CalendarService.cpp and its tests only, everything else uses
// CalendarService.h. Uses only standard C++, so tests/ can run it on a PC.
#pragma once
#include <ctime>
#include <functional>
#include <string>
#include <string_view>

#include "CalendarService.h"

// Cleans up a link as the user copied it. Returns nullptr, or what is wrong with it, to show
const char* Calendar_CleanLink(std::string_view typed, std::string* link);
std::string Calendar_HostOf(const std::string& link);

// Fills in what to show, from events in the order of their start. `to_local` is Clock_ToLocal
void Calendar_Choose(const PsramVector<CalendarEvent>& events, time_t now, const std::function<struct tm(time_t)>& to_local,
                     CalendarInfo* info);
