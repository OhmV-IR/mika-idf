// The part of the clock service that uses ESP-IDF. For the clock service only, everything else uses ClockService.h.
// The tests have their own version.
#pragma once
#include <chrono>
#include <ctime>

// The system time, in UTC since 1970. What time(NULL) returns, in microseconds
std::chrono::microseconds ClockDriver_Get();
void ClockDriver_Set(std::chrono::microseconds utc);

// Moves the system time by this much gradually, so that it never goes back. Half a second takes 32 seconds.
// Replaces an adjustment that is still going on.
void ClockDriver_Adjust(std::chrono::microseconds by);

struct tm ClockDriver_ToLocal(time_t utc);

// Asks the time server now, and then once an hour. If there is no answer, it asks again after 30 seconds (15 of waiting
// for it, and 15 more), and then less and less often. Call it again to ask now. Answers arrive in `answer`, on the
// network's task, whose stack is small.
void ClockDriver_AskTime(void (*answer)(std::chrono::microseconds utc));
