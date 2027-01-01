/**
 * The time: from the internet after connecting and then once an hour, and from the clock chip after a restart. Without
 * CONFIG_MIKA_TIME_SERVER, only from the chip and the user.
 *
 * The time cannot be trusted until it came from one of these, or the user set it. Until then Clock_Now returns false,
 * there are no EVENT_CLOCK and EVENT_CLOCK_CHANGE, screens show --:-- and alarms are not allowed. Once it can be trusted,
 * that stays so until the device restarts.
 *
 * EVENT_CLOCK comes every second. EVENT_CLOCK_CHANGE comes right after it if there is more to tell: the first time, and
 * when the time jumps, or the minute or the day changes. After a jump, look at the time again, because minutes may have
 * been skipped or come twice. Corrections of less than half a second are made gradually, and are no jump.
 *
 * The device counts in UTC: the system time (time(NULL)), the clock chip and all functions here. Local time is only for
 * people, and is what the events have. It follows the TZ variable of the C library, and is the same as UTC without it.
 * The minutes and days of the events are local ones. A change of TZ needs no call here: the next EVENT_CLOCK, within a
 * second, has the new local time, and EVENT_CLOCK_CHANGE says if that is another minute or day. It is not a jump.
 *
 * From local time to UTC: mktime, with tm_isdst -1.
 *
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 */
#pragma once
#include <ctime>
#include <functional>

bool Clock_Start();

// False if the time cannot be trusted, and then `utc` is unchanged.
bool Clock_Now(time_t* utc);

struct tm Clock_ToLocal(time_t utc);

// Sets the time by hand. It counts until the next answer of the time server, and is kept in the clock chip.
// False, and nothing changes, if it is not from 2026 to 2099. 31 December 2025 counts too, as 2026 has begun by then
// east of Greenwich.
// `no_zone`: there was no time zone to turn what the user typed into UTC, so `utc` is what their clock shows.
bool Clock_Set(time_t utc, bool no_zone = false);

// For the time zone service, once there is a zone. If the time was set by hand with none, `utc_of` gets what the clock
// shows, in seconds since 1970 as if it were UTC, and returns the UTC of that, which the clock then has: the user sees
// the time that they typed. Otherwise, also if the time server answered since, `utc_of` is not called.
// It is called with a lock held, so it must not call the clock service.
void Clock_GiveZone(const std::function<time_t(time_t wall)>& utc_of);
