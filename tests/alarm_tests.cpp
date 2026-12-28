// Tests for the alarms and the timer: when they ring, with time that the test passes in and a pretend time zone with
// daylight saving, and the service, with a pretend speaker, player, radio, screen and storage.
// See CMakeLists.txt for how to run them.
#include "AlarmService.h"
#include "AlarmSound.h"
#include "AudioFile.h"
#include "AudioService.h"
#include "ClockService.h"
#include "DisplayService.h"
#include "Events.h"
#include "Messages.h"
#include "PlayerService.h"
#include "RadioService.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "Storage.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace std::chrono;
using namespace std::chrono_literals;

static std::atomic<int> s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// UTC
static time_t At(int year_number, unsigned month_number, unsigned day_number, int hour = 0, int minute = 0, int second = 0) {
    const sys_days date = year(year_number) / month(month_number) / day(day_number);
    return (time_t)(seconds(date.time_since_epoch()) + hours(hour) + minutes(minute) + seconds(second)).count();
}

// ---- A pretend time zone, as in most of Europe: an hour ahead of UTC, and two from the last Sunday of March to the last
// Sunday of October, changing at 1:00 UTC ----

static std::atomic<int> s_moved = 0;  // Hours, as if the device was taken to another zone

static struct tm Europe(time_t utc) {
    const year in = year_month_day(floor<days>(sys_seconds(seconds(utc)))).year();
    const auto change = [in](month of) { return sys_seconds(sys_days(in / of / Sunday[last])) + 1h; };
    const bool summer = sys_seconds(seconds(utc)) >= change(March) && sys_seconds(seconds(utc)) < change(October);
    const sys_seconds local = sys_seconds(seconds(utc)) + hours((summer ? 2 : 1) + s_moved);
    const sys_days date = floor<days>(local);
    const year_month_day calendar(date);
    const hh_mm_ss clock(local - date);
    struct tm result = {};
    result.tm_year = int(calendar.year()) - 1900;
    result.tm_mon = static_cast<int>(unsigned(calendar.month())) - 1;
    result.tm_mday = static_cast<int>(unsigned(calendar.day()));
    result.tm_hour = static_cast<int>(clock.hours().count());
    result.tm_min = static_cast<int>(clock.minutes().count());
    result.tm_sec = static_cast<int>(clock.seconds().count());
    result.tm_wday = static_cast<int>(weekday(date).c_encoding());
    return result;
}

static constexpr uint8_t MONDAY = 1, FRIDAY = 1 << 4, SUNDAY = 1 << 6, EVERY_DAY = 127;

// The logic with a clock that the test turns. 5 January 2027 is a Tuesday
struct Rig {
    AlarmLogic logic{Europe};
    AlarmLogic::Time steady = AlarmLogic::Time(1000h);
    std::optional<time_t> utc;
    std::vector<Alarm> missed;

    explicit Rig(std::optional<time_t> start = At(2027, 1, 5, 4, 0)) : utc(start) { Look(); }

    void Look() {
        for (const Alarm& alarm : logic.Update(utc, steady)) {
            missed.push_back(alarm);
        }
    }

    // Time passes, and the logic is asked every second
    void Pass(seconds time) {
        for (seconds passed = 0s; passed < time; passed += 1s) {
            steady += 1s;
            if (utc) {
                ++*utc;
            }
            Look();
        }
    }

    // The clock is set, which takes no time
    void Set_Clock(time_t to) {
        utc = to;
        Look();
    }

    // Passes time until this moment, a minute at a step, and returns when something started to ring in between
    std::vector<time_t> Rings_Until(time_t end) {
        std::vector<time_t> rings;
        uint32_t starts = logic.Starts();
        while (*utc < end) {
            const seconds step(60 - *utc % 60);  // To the start of the next one, when alarms are due
            steady += step;
            *utc += step.count();
            Look();
            if (logic.Starts() != starts) {
                starts = logic.Starts();
                rings.push_back(*utc);
                logic.Stop();
            }
        }
        return rings;
    }

    AlarmResult Add(int hour, int minute, int days = 0) { return logic.Add(hour, minute, days, utc); }
    Alarm First() const { return logic.List().at(0); }
    bool Ringing() const { return logic.AlarmRinging(); }
};

// ---- Alarms ----

static void Alarms_are_refused_without_the_time() {
    printf("Alarms are refused while the time is unknown, and there are at most 10\n");
    Rig rig(std::nullopt);
    CHECK(rig.Add(7, 0) == ALARM_NO_TIME);
    CHECK(rig.logic.List().empty());

    rig.utc = At(2027, 1, 5, 4, 0);
    CHECK(rig.Add(24, 0) == ALARM_INVALID && rig.Add(-1, 0) == ALARM_INVALID && rig.Add(0, 60) == ALARM_INVALID &&
          rig.Add(0, 0, 128) == ALARM_INVALID);
    for (int i = 0; i < 10; i++) {
        CHECK(rig.Add(7, i) == ALARM_OK);
    }
    CHECK(rig.Add(8, 0) == ALARM_FULL);
    CHECK(rig.logic.List().size() == 10);

    const uint32_t id = rig.First().id;
    CHECK(rig.logic.Change(id, 8, 0, 0, std::nullopt) == ALARM_NO_TIME);
    CHECK(rig.logic.Turn(id, true, std::nullopt) == ALARM_NO_TIME);
    CHECK(rig.logic.Turn(id, false, std::nullopt) == ALARM_OK && !rig.First().on);  // Turning off and removing are fine
    CHECK(rig.logic.Remove(id) == ALARM_OK && rig.logic.List().size() == 9);
    CHECK(rig.logic.Remove(id) == ALARM_INVALID && rig.logic.Turn(id, false, rig.utc) == ALARM_INVALID &&
          rig.logic.Change(id, 8, 0, 0, rig.utc) == ALARM_INVALID);
    CHECK(rig.Add(8, 0) == ALARM_OK);
    CHECK(rig.logic.List().back().id != id);
}

static void A_once_only_alarm_rings_once() {
    printf("A once-only alarm rings at its time and turns off\n");
    Rig rig;  // 5:00 local
    CHECK(rig.Add(7, 0) == ALARM_OK);
    CHECK(rig.First().on && !rig.First().ringing);
    rig.Pass(2h - 1s);
    CHECK(!rig.Ringing());
    rig.Pass(1s);
    CHECK(rig.Ringing() && rig.First().ringing && rig.First().on);
    CHECK(rig.logic.RingingHour() == 7 && rig.logic.RingingMinute() == 0);
    rig.logic.Stop();
    CHECK(!rig.Ringing() && !rig.First().on);
    CHECK(rig.Rings_Until(At(2027, 1, 7)).empty());
    CHECK(rig.missed.empty());

    // A time that has passed today is tomorrow's
    CHECK(rig.Add(0, 30) == ALARM_OK);  // It is 1:00 local
    const std::vector<time_t> rings = rig.Rings_Until(At(2027, 1, 8));
    CHECK(rings == std::vector<time_t>{At(2027, 1, 7, 23, 30)});
}

static void It_repeats_on_the_chosen_days() {
    printf("It repeats on the chosen days, while it is on\n");
    Rig rig;
    CHECK(rig.Add(7, 0, MONDAY | FRIDAY) == ALARM_OK);
    const std::vector<time_t> rings = rig.Rings_Until(At(2027, 1, 13));
    CHECK((rings == std::vector<time_t>{At(2027, 1, 8, 6, 0), At(2027, 1, 11, 6, 0)}));
    CHECK(rig.First().on);

    const uint32_t id = rig.First().id;
    CHECK(rig.logic.Turn(id, false, rig.utc) == ALARM_OK);
    CHECK(rig.Rings_Until(At(2027, 1, 16)).empty());
    CHECK(rig.logic.Turn(id, true, rig.utc) == ALARM_OK);  // After Friday's time, which is not missed
    CHECK(rig.Rings_Until(At(2027, 1, 19)) == std::vector<time_t>{At(2027, 1, 18, 6, 0)});
    CHECK(rig.missed.empty());

    CHECK(rig.logic.Change(id, 9, 15, SUNDAY, rig.utc) == ALARM_OK);
    CHECK(rig.Rings_Until(At(2027, 1, 26)) == std::vector<time_t>{At(2027, 1, 24, 8, 15)});
}

static void It_snoozes_and_stops_by_itself() {
    printf("Snooze is 9 minutes, and it stops by itself after 10\n");
    Rig rig;
    CHECK(rig.Add(5, 1) == ALARM_OK);
    rig.Pass(60s);
    CHECK(rig.Ringing());
    for (int time = 0; time < 2; time++) {  // Also again
        rig.logic.Snooze(rig.steady);
        CHECK(!rig.Ringing() && rig.First().snoozed && rig.First().on);
        rig.Pass(9min - 1s);
        CHECK(!rig.Ringing());
        rig.Pass(1s);
        CHECK(rig.Ringing() && !rig.First().snoozed);
    }
    rig.Pass(10min - 1s);
    CHECK(rig.Ringing());
    rig.Pass(1s);
    CHECK(!rig.Ringing() && !rig.First().on && !rig.First().snoozed);
    CHECK(rig.missed.empty());

    // Turning it off, or removing it, ends a snooze
    CHECK(rig.logic.Turn(rig.First().id, true, rig.utc) == ALARM_OK);
    rig.Set_Clock(At(2027, 1, 6, 4, 0, 59));
    rig.Pass(1s);
    CHECK(rig.Ringing());
    rig.logic.Snooze(rig.steady);
    CHECK(rig.logic.Turn(rig.First().id, true, rig.utc) == ALARM_OK && rig.First().snoozed);  // It is on already
    CHECK(rig.logic.Turn(rig.First().id, false, rig.utc) == ALARM_OK && !rig.First().on && !rig.First().snoozed);
    const uint32_t starts = rig.logic.Starts();
    rig.Pass(10min);
    CHECK(rig.logic.Starts() == starts);
}

static void Two_alarms_at_once() {
    printf("Two alarms at once\n");
    Rig rig;
    CHECK(rig.Add(5, 1) == ALARM_OK && rig.Add(5, 1, EVERY_DAY) == ALARM_OK);
    rig.Pass(60s);
    CHECK(rig.logic.List()[0].ringing && rig.logic.List()[1].ringing);
    rig.logic.Stop();  // Both
    CHECK(!rig.Ringing() && !rig.logic.List()[0].on && rig.logic.List()[1].on);

    // One starts while the other rings. Each stops 10 minutes after it started
    Rig later;
    CHECK(later.Add(5, 1) == ALARM_OK && later.Add(5, 6) == ALARM_OK);
    later.Pass(6min);
    CHECK(later.logic.List()[0].ringing && later.logic.List()[1].ringing);
    CHECK(later.logic.RingingMinute() == 6);
    later.Pass(5min);
    CHECK(!later.logic.List()[0].ringing && later.logic.List()[1].ringing);
    later.Pass(5min);
    CHECK(!later.Ringing());

    // One rings while the other is snoozed, which stays snoozed
    Rig snoozed;
    CHECK(snoozed.Add(5, 1) == ALARM_OK && snoozed.Add(5, 3) == ALARM_OK);
    snoozed.Pass(60s);
    snoozed.logic.Snooze(snoozed.steady);
    snoozed.Pass(2min);
    CHECK(!snoozed.logic.List()[0].ringing && snoozed.logic.List()[0].snoozed && snoozed.logic.List()[1].ringing);
    snoozed.logic.Stop();
    CHECK(!snoozed.Ringing() && snoozed.logic.List()[0].snoozed);
    snoozed.Pass(7min);
    CHECK(snoozed.logic.List()[0].ringing && !snoozed.logic.List()[1].ringing);
}

static void Missed_alarms_are_reported_not_rung() {
    printf("An alarm that was missed while off is reported, not rung late\n");
    Rig before;
    CHECK(before.Add(7, 0) == ALARM_OK && before.Add(8, 0, EVERY_DAY) == ALARM_OK && before.Add(23, 0) == ALARM_OK);
    const std::string kept = before.logic.Format();

    // Off until 9:00 local
    Rig after(std::nullopt);
    after.logic.Load(kept);
    after.Set_Clock(At(2027, 1, 5, 8, 0));
    CHECK(!after.Ringing());
    CHECK(after.missed.size() == 2 && after.missed[0].hour == 7 && after.missed[1].hour == 8);
    CHECK(!after.logic.List()[0].on && after.logic.List()[1].on && after.logic.List()[2].on);
    CHECK((after.Rings_Until(At(2027, 1, 6, 8, 0)) ==
           std::vector<time_t>{At(2027, 1, 5, 22, 0), At(2027, 1, 6, 7, 0)}));
    CHECK(after.missed.size() == 2);  // Told once

    // The time becomes known within a minute of it, so it is not late
    Rig soon(std::nullopt);
    soon.logic.Load(kept);
    soon.Set_Clock(At(2027, 1, 5, 6, 0, 59));
    CHECK(soon.Ringing() && soon.missed.empty());
    Rig late(std::nullopt);
    late.logic.Load(kept);
    late.Set_Clock(At(2027, 1, 5, 6, 1, 1));
    CHECK(!late.Ringing() && late.missed.size() == 1);

    // Missed for days, and due just now
    Rig days_later(std::nullopt);
    days_later.logic.Load(kept);
    days_later.Set_Clock(At(2027, 1, 9, 7, 0, 30));
    CHECK(days_later.logic.List()[1].ringing);
    CHECK(days_later.missed.size() == 3);
}

static void The_clock_is_corrected() {
    printf("The clock is corrected while it is on\n");
    Rig rig;
    CHECK(rig.Add(7, 0, EVERY_DAY) == ALARM_OK);
    rig.Set_Clock(At(2027, 1, 5, 6, 5));  // Past it, by a little
    CHECK(rig.Ringing() && rig.missed.empty());
    rig.logic.Stop();
    rig.Set_Clock(At(2027, 1, 5, 5, 59, 30));  // And back again: not twice
    CHECK(rig.Rings_Until(At(2027, 1, 5, 7, 0)).empty());

    rig.Set_Clock(At(2027, 1, 5, 4, 0));  // Back by hours: it is still to come
    CHECK(rig.Rings_Until(At(2027, 1, 5, 7, 0)) == std::vector<time_t>{At(2027, 1, 5, 6, 0)});

    rig.Set_Clock(At(2027, 1, 6, 9, 0));  // Far past it
    CHECK(!rig.Ringing() && rig.missed.size() == 1);

    s_moved = 3;  // Another zone: 7:00 is three hours earlier
    CHECK(rig.Rings_Until(At(2027, 1, 7, 12, 0)) == std::vector<time_t>{At(2027, 1, 7, 3, 0)});
    s_moved = 0;
}

static void The_zone_moves_west() {
    printf("A move to a zone further west reports nothing as missed, and it rings when the clock there shows the time\n");
    // A once-only alarm for tomorrow
    Rig once(At(2027, 1, 5, 9, 0));  // 10:00 local
    CHECK(once.Add(9, 0) == ALARM_OK);
    CHECK(once.Rings_Until(At(2027, 1, 5, 19, 0)).empty());
    s_moved = -5;
    once.Look();
    CHECK(once.missed.empty() && once.First().on && !once.Ringing());
    CHECK(once.Rings_Until(At(2027, 1, 7)) == std::vector<time_t>{At(2027, 1, 6, 13, 0)});
    s_moved = 0;

    // A daily one that rang already
    for (const int west : {1, 5, 9}) {
        Rig daily;  // 5:00 local
        CHECK(daily.Add(7, 0, EVERY_DAY) == ALARM_OK);
        CHECK(daily.Rings_Until(At(2027, 1, 5, 19, 0)) == std::vector<time_t>{At(2027, 1, 5, 6, 0)});
        s_moved = -west;
        daily.Look();
        CHECK(daily.missed.empty() && !daily.Ringing());
        CHECK(daily.Rings_Until(At(2027, 1, 6, 20, 0)) == std::vector<time_t>{At(2027, 1, 6, 6 + west, 0)});
        CHECK(daily.missed.empty());
        s_moved = 0;
    }

    // One that is still to come today comes later
    Rig later(At(2027, 1, 5, 9, 0));
    CHECK(later.Add(12, 0) == ALARM_OK);
    s_moved = -5;
    CHECK(later.Rings_Until(At(2027, 1, 6)) == std::vector<time_t>{At(2027, 1, 5, 16, 0)});
    CHECK(later.missed.empty());
    s_moved = 0;

    // The night that daylight saving starts: 2:30 rang at the jump, and a zone further west still has a 2:30 that night
    Rig spring(At(2027, 3, 27, 11, 0));
    CHECK(spring.Add(2, 30, EVERY_DAY) == ALARM_OK);
    CHECK(spring.Rings_Until(At(2027, 3, 28, 10, 0)) == std::vector<time_t>{At(2027, 3, 28, 1, 0)});
    s_moved = -1;
    spring.Look();
    CHECK(spring.missed.empty() && !spring.Ringing());  // The clock there shows 11:00
    CHECK(spring.Rings_Until(At(2027, 3, 29, 10, 0)) == std::vector<time_t>{At(2027, 3, 29, 1, 30)});
    s_moved = 0;

    // The night that it ends: moved between the two times that the clock shows 2:30
    Rig autumn(At(2027, 10, 30, 11, 0));
    CHECK(autumn.Add(2, 30, EVERY_DAY) == ALARM_OK);
    CHECK(autumn.Rings_Until(At(2027, 10, 31, 0, 45)) == std::vector<time_t>{At(2027, 10, 31, 0, 30)});
    s_moved = -1;  // The clock there shows 1:45, so it has 2:30 to come, once
    CHECK((autumn.Rings_Until(At(2027, 11, 1, 10, 0)) ==
           std::vector<time_t>{At(2027, 10, 31, 2, 30), At(2027, 11, 1, 2, 30)}));
    CHECK(autumn.missed.empty());
    s_moved = 0;
}

static void A_time_that_the_clock_shows_again() {
    printf("After a move west it rings the next time the clock there shows its time, even one it rang at before\n");
    Rig once(At(2027, 1, 5, 9, 0));  // 10:00 local, so 9:00 is for tomorrow
    CHECK(once.Add(9, 0) == ALARM_OK);
    once.Look();
    s_moved = -5;  // 5:00 there
    CHECK(once.Rings_Until(At(2027, 1, 7)) == std::vector<time_t>{At(2027, 1, 5, 13, 0)});
    s_moved = 0;

    Rig daily;
    CHECK(daily.Add(7, 0, EVERY_DAY) == ALARM_OK);
    CHECK(daily.Rings_Until(At(2027, 1, 5, 6, 30)) == std::vector<time_t>{At(2027, 1, 5, 6, 0)});
    s_moved = -5;  // 2:30 there
    CHECK(daily.Rings_Until(At(2027, 1, 5, 13, 0)) == std::vector<time_t>{At(2027, 1, 5, 11, 0)});
    CHECK(daily.missed.empty());
    s_moved = 0;

    // Also when the zone moved while it was off
    Rig before;
    CHECK(before.Add(7, 0, EVERY_DAY) == ALARM_OK);
    CHECK(before.Rings_Until(At(2027, 1, 5, 6, 30)).size() == 1);
    s_moved = -5;
    Rig after(std::nullopt);
    after.logic.Load(before.logic.Format());
    after.Set_Clock(At(2027, 1, 5, 7, 0));
    CHECK(after.missed.empty() && !after.Ringing());
    CHECK(after.Rings_Until(At(2027, 1, 5, 13, 0)) == std::vector<time_t>{At(2027, 1, 5, 11, 0)});
    s_moved = 0;
}

static void The_zone_moves_while_it_is_off() {
    printf("The zone moved while it was off: only what the clock passed since the alarm was set is missed\n");
    Rig before;
    CHECK(before.Add(7, 0, EVERY_DAY) == ALARM_OK);
    CHECK(before.Rings_Until(At(2027, 1, 5, 9, 0)).size() == 1);
    CHECK(before.Add(9, 0) == ALARM_OK);  // For tomorrow
    const std::string kept = before.logic.Format();
    for (const int west : {1, 5, 9}) {
        s_moved = -west;
        Rig after(std::nullopt);
        after.logic.Load(kept);
        after.Set_Clock(At(2027, 1, 5, 19, 0));
        CHECK(after.missed.empty() && !after.Ringing() && after.logic.List()[0].on && after.logic.List()[1].on);
        CHECK((after.Rings_Until(At(2027, 1, 6, 20, 0)) ==
               std::vector<time_t>{At(2027, 1, 6, 6 + west, 0), At(2027, 1, 6, 8 + west, 0)}));
        s_moved = 0;
    }

    // East, past a time that the clock there showed before the alarm was set
    Rig morning;  // 5:00 local
    CHECK(morning.Add(7, 0) == ALARM_OK);
    s_moved = 5;
    Rig east(std::nullopt);
    east.logic.Load(morning.logic.Format());
    east.Set_Clock(At(2027, 1, 5, 4, 30));  // 10:30 there
    CHECK(east.missed.empty() && east.First().on && !east.Ringing());
    CHECK(east.Rings_Until(At(2027, 1, 7)) == std::vector<time_t>{At(2027, 1, 6, 1, 0)});
    s_moved = 0;

    // East, past a time that it showed afterwards
    Rig evening(At(2027, 1, 4, 21, 0));
    CHECK(evening.Add(7, 0) == ALARM_OK);
    s_moved = 5;
    Rig passed(std::nullopt);
    passed.logic.Load(evening.logic.Format());
    passed.Set_Clock(At(2027, 1, 5, 4, 30));
    CHECK(passed.missed.size() == 1 && !passed.First().on && !passed.Ringing());
    s_moved = 0;
}

static void Daylight_saving_starts() {
    printf("Daylight saving starts: an alarm in the skipped hour rings when the clock jumps over it\n");
    // On 28 March 2027, 2:00 becomes 3:00 at 1:00 UTC
    Rig rig(At(2027, 3, 27, 11, 0));
    CHECK(rig.Add(2, 30, EVERY_DAY) == ALARM_OK && rig.Add(7, 0, EVERY_DAY) == ALARM_OK);
    CHECK((rig.Rings_Until(At(2027, 3, 29, 6, 0)) ==
           std::vector<time_t>{At(2027, 3, 28, 1, 0), At(2027, 3, 28, 5, 0), At(2027, 3, 29, 0, 30), At(2027, 3, 29, 5, 0)}));
    CHECK(rig.missed.empty());

    Rig earlier(At(2027, 3, 26, 5, 30));  // The day before, 7:00 is an hour later in UTC
    CHECK(earlier.Add(7, 0) == ALARM_OK);
    CHECK(earlier.Rings_Until(At(2027, 3, 27, 12, 0)) == std::vector<time_t>{At(2027, 3, 26, 6, 0)});
}

static void Daylight_saving_ends() {
    printf("Daylight saving ends: an alarm in the repeated hour rings once\n");
    // On 31 October 2027, 3:00 becomes 2:00 at 1:00 UTC
    Rig rig(At(2027, 10, 30, 11, 0));
    CHECK(rig.Add(2, 30, EVERY_DAY) == ALARM_OK && rig.Add(7, 0, EVERY_DAY) == ALARM_OK);
    CHECK((rig.Rings_Until(At(2027, 11, 1, 7, 0)) ==
           std::vector<time_t>{At(2027, 10, 31, 0, 30), At(2027, 10, 31, 6, 0), At(2027, 11, 1, 1, 30),
                               At(2027, 11, 1, 6, 0)}));
    CHECK(rig.missed.empty());

    // Snoozing and the 10 minutes do not mind the change
    Rig snooze(At(2027, 10, 31, 0, 55));
    CHECK(snooze.Add(2, 56) == ALARM_OK);
    snooze.Pass(1min);
    CHECK(snooze.Ringing());
    snooze.logic.Snooze(snooze.steady);
    snooze.Pass(9min);
    CHECK(snooze.Ringing());
}

static void It_says_how_long_until_the_next_one() {
    printf("It says how long until the next alarm rings\n");
    Rig rig;  // Tuesday, 5:00 local
    const auto left = [&rig] { return rig.logic.UntilNext(rig.utc, rig.steady); };
    CHECK(!left());
    CHECK(rig.Add(9, 0, MONDAY) == ALARM_OK && left() == 6 * 24h + 4h);
    CHECK(rig.Add(4, 59) == ALARM_OK && left() == 23h + 59min);  // Tomorrow
    CHECK(rig.Add(5, 10) == ALARM_OK && left() == 10min);
    rig.Pass(30s);
    CHECK(left() == 9min + 30s);
    const uint32_t id = rig.logic.List()[2].id;
    CHECK(rig.logic.Turn(id, false, rig.utc) == ALARM_OK && left() == 23h + 58min + 30s);
    CHECK(rig.logic.Turn(id, true, rig.utc) == ALARM_OK);

    // While it rings, the one after it counts, and once it is snoozed its return does
    rig.Pass(9min + 30s);
    CHECK(rig.Ringing() && left() == 23h + 49min);
    rig.logic.Snooze(rig.steady);
    CHECK(left() == 9min);
    rig.Pass(9min);
    rig.logic.Stop();
    CHECK(left() == 23h + 40min);

    CHECK(!rig.logic.UntilNext(std::nullopt, rig.steady));  // The time of day is not known

    // The night on which the clock goes forward is an hour shorter
    Rig spring(At(2027, 3, 27, 22, 0));  // 23:00 local
    CHECK(spring.Add(7, 0) == ALARM_OK && spring.logic.UntilNext(spring.utc, spring.steady) == 7h);
}

// The list is drawn when the clock changes, which can be just before the alarm task has seen the new time
static void How_long_until_the_next_one_is_right_at_once() {
    printf("How long until the next alarm is right as soon as the clock changes\n");
    const auto stays = [](Rig& rig, seconds expected) {  // Before and after Update has seen the new time
        const auto before = rig.logic.UntilNext(rig.utc, rig.steady);
        const uint32_t starts = rig.logic.Starts();
        rig.Look();
        return before == expected && rig.logic.UntilNext(rig.utc, rig.steady) == expected && rig.logic.Starts() == starts;
    };

    // The time becomes known after three days off, at 12:00 local
    Rig before_off;
    CHECK(before_off.Add(7, 0, EVERY_DAY) == ALARM_OK);
    Rig off(std::nullopt);
    off.logic.Load(before_off.logic.Format());
    off.utc = At(2027, 1, 8, 11, 0);
    CHECK(stays(off, 19h));
    CHECK(off.missed.size() == 1);  // Asking does not use up the report

    // The clock is set back a day, to 6:00 local
    Rig back(At(2027, 1, 6, 7, 0));
    CHECK(back.Add(7, 0, EVERY_DAY) == ALARM_OK);
    back.utc = At(2027, 1, 5, 5, 0);
    CHECK(stays(back, 1h));

    // The device is taken west, where it is 6:30 again after the alarm of 7:00 has rung
    Rig west(At(2027, 1, 5, 5, 0));
    CHECK(west.Add(7, 0, EVERY_DAY) == ALARM_OK);
    west.Pass(1h + 30min);
    west.logic.Stop();
    s_moved = -1;
    CHECK(stays(west, 30min));
    s_moved = 0;
}

static void Alarms_are_kept_as_text() {
    printf("Alarms are kept as text, and damaged lines are left out\n");
    Rig rig;
    CHECK(rig.Add(0, 0) == ALARM_OK && rig.Add(23, 59, MONDAY | SUNDAY) == ALARM_OK);
    CHECK(rig.logic.Turn(rig.First().id, false, rig.utc) == ALARM_OK);
    AlarmLogic loaded(Europe);
    loaded.Load(rig.logic.Format());
    CHECK(loaded.Format() == rig.logic.Format());
    const std::vector<Alarm> list = loaded.List();
    CHECK(list.size() == 2 && !list[0].on && list[1].on && list[1].hour == 23 && list[1].minute == 59 &&
          list[1].days == (MONDAY | SUNDAY) && list[0].id != list[1].id);

    AlarmLogic damaged(Europe);
    damaged.Load("nonsense\n\n25 0 0 1 0 0\n7 0\n7 0 0 1 0\n7 0 200 1 0 0\n7 30 0 1 5 5\r\n");
    CHECK(damaged.List().size() == 1 && damaged.List()[0].minute == 30);

    std::string many;
    for (int i = 0; i < 15; i++) {
        many += "7 " + std::to_string(i) + " 0 1 0 0\n";
    }
    AlarmLogic full(Europe);
    full.Load(many);
    CHECK(full.List().size() == ALARM_MOST);
}

// ---- The timer ----

static void The_timer_counts_down() {
    printf("The timer starts, pauses, resumes and cancels, whatever the clock does\n");
    Rig rig(std::nullopt);  // It needs no time of day
    CHECK(rig.logic.Timer(rig.steady).state == TIMER_IDLE);
    CHECK(!rig.logic.StartTimer(0, rig.steady) && !rig.logic.StartTimer(TIMER_LONGEST_SECONDS + 1, rig.steady));
    CHECK(rig.logic.StartTimer(TIMER_LONGEST_SECONDS, rig.steady));
    CHECK(rig.logic.StartTimer(300, rig.steady));
    CHECK((rig.logic.Timer(rig.steady) == TimerEvent{TIMER_RUNNING, 300, 300}));
    CHECK(rig.logic.Timer(rig.steady + 1ms).left == 300);  // Rounded up
    rig.Pass(100s);
    rig.utc = At(2027, 1, 5);
    rig.Set_Clock(At(2030, 1, 1));
    rig.Set_Clock(At(2026, 1, 1));
    CHECK(rig.logic.Timer(rig.steady).left == 200);

    rig.logic.PauseTimer(rig.steady);
    rig.Pass(1000s);
    CHECK((rig.logic.Timer(rig.steady) == TimerEvent{TIMER_PAUSED, 300, 200}));
    rig.logic.PauseTimer(rig.steady);  // Twice changes nothing
    rig.logic.ResumeTimer(rig.steady);
    rig.logic.ResumeTimer(rig.steady + 50s);
    rig.Pass(199s);
    CHECK(!rig.logic.TimerRinging());
    rig.Pass(1s);
    CHECK(rig.logic.TimerRinging());
    CHECK((rig.logic.Timer(rig.steady) == TimerEvent{TIMER_RINGING, 300, 0}));
    rig.Pass(10min - 1s);
    CHECK(rig.logic.TimerRinging());
    rig.Pass(1s);  // Stops by itself, and can be started again for a while
    CHECK((rig.logic.Timer(rig.steady) == TimerEvent{TIMER_FINISHED, 300, 0}) && !rig.logic.TimerRinging());
    rig.logic.PauseTimer(rig.steady);
    rig.logic.ResumeTimer(rig.steady);
    rig.logic.Stop();
    rig.Pass(10min - 1s);
    CHECK(rig.logic.Timer(rig.steady).state == TIMER_FINISHED && rig.logic.TimerLeft(rig.steady) == 0s);
    rig.Pass(1s);
    CHECK(rig.logic.Timer(rig.steady).state == TIMER_IDLE);

    CHECK(rig.logic.StartTimer(10, rig.steady));
    rig.logic.CancelTimer();
    rig.Pass(20s);
    CHECK(rig.logic.Timer(rig.steady).state == TIMER_IDLE && !rig.logic.TimerRinging());
    rig.logic.ResumeTimer(rig.steady);  // There is nothing to resume
    CHECK(rig.logic.Timer(rig.steady).state == TIMER_IDLE);

    CHECK(rig.logic.StartTimer(5, rig.steady));
    rig.Pass(5s);
    rig.logic.Snooze(rig.steady);  // As the button does: a timer just stops
    CHECK((rig.logic.Timer(rig.steady) == TimerEvent{TIMER_FINISHED, 5, 0}));
    CHECK(rig.logic.StartTimer(5, rig.steady));  // Again
    rig.Pass(5s);
    CHECK(rig.logic.TimerRinging());
    rig.logic.Stop();
    rig.logic.CancelTimer();  // Not again
    CHECK(rig.logic.Timer(rig.steady).state == TIMER_IDLE);

    // Not rounded, for a ring that drains smoothly
    CHECK(rig.logic.StartTimer(300, rig.steady) && rig.logic.TimerLeft(rig.steady + 250ms) == 299750ms);
    rig.logic.PauseTimer(rig.steady + 250ms);
    CHECK(rig.logic.TimerLeft(rig.steady + 1h) == 299750ms);
    rig.logic.ResumeTimer(rig.steady + 1h);
    CHECK(rig.logic.TimerLeft(rig.steady + 2h) == 0s);
}

static void The_timer_and_an_alarm_at_once() {
    printf("The timer and an alarm at once\n");
    Rig rig;
    CHECK(rig.Add(5, 1) == ALARM_OK && rig.logic.StartTimer(60, rig.steady));
    rig.Pass(60s);
    CHECK(rig.Ringing() && rig.logic.TimerRinging());
    rig.logic.Snooze(rig.steady);
    CHECK(!rig.Ringing() && !rig.logic.TimerRinging() && rig.First().snoozed);
    CHECK(rig.logic.StartTimer(60, rig.steady));
    rig.Pass(9min);
    CHECK(rig.Ringing() && rig.logic.TimerRinging());
    rig.logic.Stop();
    CHECK(!rig.Ringing() && !rig.logic.TimerRinging());
}

static void A_sleep_timer_stops_the_music_and_does_not_ring() {
    printf("A sleep timer says once that the music must stop, and does not ring\n");
    Rig rig(std::nullopt);
    const uint32_t starts = rig.logic.Starts();
    CHECK(!rig.logic.StartTimer(0, rig.steady, TIMER_STOPS_MUSIC));
    CHECK(rig.logic.StartTimer(1800, rig.steady, TIMER_STOPS_MUSIC));
    CHECK((rig.logic.Timer(rig.steady) == TimerEvent{TIMER_RUNNING, 1800, 1800, TIMER_STOPS_MUSIC}));
    rig.Pass(100s);
    rig.logic.SetSong(200, 5);  // Not about this one
    rig.logic.EndSong();
    rig.logic.PauseTimer(rig.steady);
    rig.Pass(1h);
    CHECK((rig.logic.Timer(rig.steady) == TimerEvent{TIMER_PAUSED, 1800, 1700, TIMER_STOPS_MUSIC}));
    rig.logic.ResumeTimer(rig.steady);
    rig.Pass(1699s);
    CHECK(!rig.logic.TakeMusicStop() && rig.logic.TimerLeft(rig.steady) == 1s);
    rig.Pass(1s);
    CHECK(rig.logic.Timer(rig.steady).state == TIMER_IDLE && rig.logic.Starts() == starts);
    CHECK(rig.logic.TakeMusicStop() && !rig.logic.TakeMusicStop());

    CHECK(rig.logic.StartTimer(60, rig.steady, TIMER_STOPS_MUSIC));
    rig.logic.CancelTimer();
    rig.Pass(2min);
    CHECK(!rig.logic.TakeMusicStop());
    CHECK(rig.logic.StartTimer(60, rig.steady, TIMER_STOPS_MUSIC) && rig.logic.StartTimer(60, rig.steady));
    rig.Pass(1min);  // The one after it rings as ever
    CHECK(rig.logic.TimerRinging() && !rig.logic.TakeMusicStop());
    rig.logic.Stop();

    // For the end of the song, it follows that, however long it takes
    rig.logic.StartSongTimer(200, 150);
    CHECK((rig.logic.Timer(rig.steady) == TimerEvent{TIMER_RUNNING, 200, 150, TIMER_STOPS_AFTER_SONG}));
    rig.Pass(1h);
    rig.logic.PauseTimer(rig.steady);
    rig.logic.SetSong(180, 90);
    CHECK((rig.logic.Timer(rig.steady) == TimerEvent{TIMER_RUNNING, 180, 90, TIMER_STOPS_AFTER_SONG}));
    CHECK(rig.logic.TimerLeft(rig.steady) == 90s && !rig.logic.TakeMusicStop());
    rig.logic.EndSong();
    CHECK(rig.logic.Timer(rig.steady).state == TIMER_IDLE && rig.logic.Starts() == starts + 1);
}

// ---- What the service needs ----

static std::mutex s_fake_mutex;
static std::optional<time_t> s_utc;
static std::string s_file;
static bool s_has_file = false;
static bool s_unreadable = false;
static bool s_saves_work = true;
static int s_saves = 0;
static const AudioSource* s_playing = nullptr;
static int s_plays = 0;
static PlayerState s_player = PLAYER_STOPPED;
static int s_pauses = 0;
static int s_resumes = 0;
static RadioState s_radio = RADIO_STOPPED;
static std::vector<size_t> s_radio_plays;
static bool s_stop_after_song = false;
static uint32_t s_position = 0;
static constexpr uint32_t SONG_SECONDS = 200;
static std::optional<milliseconds> s_fade;  // Over how long the music fades out, while it does
static int s_fades = 0;
static bool s_loud_too_soon = false;  // The fade was ended while the music still played
static bool s_slow_player = false;    // It carries nothing out
static int s_wakes = 0;
static seconds s_kept_awake = 0s;

template <typename Work>
static auto Fake(Work work) {
    std::lock_guard<std::mutex> lock(s_fake_mutex);
    return work();
}

bool Clock_Now(time_t* utc) {
    return Fake([utc] {
        if (s_utc) {
            *utc = *s_utc;
        }
        return s_utc.has_value();
    });
}
struct tm Clock_ToLocal(time_t utc) { return Europe(utc); }

// A settings store that holds nothing
bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char*, int32_t*) { return false; }
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }

StorageLoadResult Storage_Load(const char* name, std::string* contents) {
    CHECK(std::string(name) == "alarms.txt");
    return Fake([contents] {
        if (s_unreadable) {
            return STORAGE_ERROR;
        }
        if (!s_has_file) {
            return STORAGE_NO_FILE;
        }
        *contents = s_file;
        return STORAGE_LOADED;
    });
}
bool Storage_Save(const char*, const std::string& contents) {
    return Fake([&contents] {
        s_saves++;
        if (s_saves_work) {
            s_file = contents;
            s_has_file = true;
        }
        return s_saves_work;
    });
}

void Audio_Play(AudioSource& source) {
    Fake([&source] {
        s_playing = &source;
        return ++s_plays;
    });
}
static bool s_headphones = false;
bool Audio_HasHeadphones() {
    return Fake([] { return s_headphones; });
}
bool Audio_IsCurrent(const AudioSource& source) {
    return Fake([&source] { return s_playing == &source; });
}
void Audio_StopIf(const AudioSource& source) {
    Fake([&source] {
        if (s_playing == &source) {
            s_playing = nullptr;
        }
        return 0;
    });
}

PlayerEvent Player_Status() {
    return Fake([] { return PlayerEvent{s_player, REPEAT_OFF, false, 1, s_position, SONG_SECONDS}; });
}
void Player_Pause() {
    Fake([] {
        s_player = PLAYER_PAUSED;
        return ++s_pauses;
    });
}
void Player_Resume() {
    Fake([] {
        s_player = PLAYER_PLAYING;
        return ++s_resumes;
    });
}

void Player_PauseAll() {
    Fake([] {
        if (!s_slow_player) {
            s_player = s_player == PLAYER_PLAYING ? PLAYER_PAUSED : s_player;
            s_radio = RADIO_STOPPED;
        }
        return 0;
    });
}
void Player_StopAfterSong(bool stop) {
    Fake([stop] { return s_stop_after_song = stop; });
}
bool Player_StopsAfterSong() {
    return Fake([] { return s_stop_after_song; });
}

void AudioFile_FadeOut(milliseconds over) {
    Fake([over] {
        s_fade = over;
        return ++s_fades;
    });
}
void AudioFile_EndFade() {
    Fake([] {
        s_loud_too_soon = s_loud_too_soon || s_player == PLAYER_PLAYING || s_radio == RADIO_PLAYING;
        s_fade.reset();
        return 0;
    });
}

RadioStatus Radio_Status() {
    return Fake([] { return RadioStatus{s_radio, RadioFailure(), 2, "", "", ""}; });
}
void Radio_Stop() {
    Fake([] { return s_radio = RADIO_STOPPED; });
}
void Radio_Play(size_t station) {
    Fake([station] {
        s_radio_plays.push_back(station);
        return s_radio = RADIO_PLAYING;
    });
}

bool Display_Wake() {
    // What reacts to the wake must know already that something rings, so that it does not interrupt
    Event event;
    CHECK(Events_Latest(EVENT_ALARM, &event) && (event.alarm.alarm || event.alarm.timer));
    Fake([] { return ++s_wakes; });
    return false;
}
void Display_KeepAwake(AwakeReason reason, seconds time) {
    CHECK(reason == AWAKE_RINGING);
    Fake([time] { return s_kept_awake = time; });
}

bool Service_StartTask(const char*, void (*run)(), uint32_t stack_bytes, unsigned) {
    CHECK(stack_bytes >= 8192);  // It saves
    std::thread(run).detach();
    return true;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

// ---- The service. In this order: it cannot be started again, as the device can ----

static bool Wait_For(const std::function<bool()>& done, milliseconds longest = 5s) {
    const auto end = steady_clock::now() + longest;
    while (!done()) {
        if (steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(10ms);
    }
    return true;
}

static void Settle() {
    std::this_thread::sleep_for(500ms);
}

static void Set_Clock(std::optional<time_t> utc) {
    Fake([utc] { return s_utc = utc; });
}

static bool Plays_The_Alarm() {
    return Fake([] { return s_playing != nullptr; });
}

// The title and text of the next message, which is then closed. Empty if there is none
static std::string Shown() {
    Message message;
    if (!Messages_Next(&message)) {
        return "";
    }
    Messages_Closed(message.number, false);
    return std::string(message.title) + ": " + message.text;
}

static AlarmEvent Latest_Alarm() {
    Event event = {};
    CHECK(Events_Latest(EVENT_ALARM, &event));
    return event.alarm;
}

static void Start_Service() {
    CHECK(Alarm_Add(7, 0, 0) == ALARM_UNAVAILABLE);  // Not started yet
    CHECK(Alarm_Start());
    Event event;
    CHECK(Wait_For([&event] { return Events_Latest(EVENT_TIMER, &event); }));
}

static void The_service_rings_and_gives_the_sound_back() {
    printf("The service rings, makes the music wait and saves the alarms\n");
    Start_Service();
    CHECK(!Latest_Alarm().alarm && !Latest_Alarm().timer);
    CHECK(Alarm_Add(7, 0, 0) == ALARM_NO_TIME);

    // The timer, without the time of day, over music
    Fake([] { return s_player = PLAYER_PLAYING; });
    static EventInbox events("Test", {EVENT_TIMER});
    CHECK(Timer_Start(1));
    CHECK(Wait_For(Plays_The_Alarm));
    CHECK(Wait_For([] { return Latest_Alarm().timer; }));
    CHECK(Timer_Status().state == TIMER_RINGING);
    CHECK(Fake([] { return s_player == PLAYER_PAUSED && s_wakes == 1 && s_kept_awake == 10min; }));
    Event event;
    std::vector<TimerState> states;
    while (events.Receive(&event, 0)) {
        states.push_back(event.timer.state);
    }
    CHECK(!states.empty() && states.front() == TIMER_RUNNING && states.back() == TIMER_RINGING);

    // Something else takes the speaker, and music is started: the ringing wins
    static AlarmSound other;
    Audio_Play(other);
    Fake([] { return s_player = PLAYER_PLAYING; });
    CHECK(Wait_For([] { return Fake([] { return s_playing != &other && s_player == PLAYER_PAUSED; }); }));
    CHECK(Fake([] { return s_resumes == 0; }));

    Ringing_Stop();
    CHECK(Wait_For([] { return Fake([] { return s_resumes == 1; }); }));
    CHECK(!Plays_The_Alarm());
    CHECK(Fake([] { return s_kept_awake == 0s; }));
    CHECK(Wait_For([] { return !Latest_Alarm().timer; }));
    CHECK((Timer_Status() == TimerEvent{TIMER_FINISHED, 1, 0}));
    CHECK(Timer_Start(1500));
    std::chrono::milliseconds left = {};
    CHECK(Timer_Status(&left).state == TIMER_RUNNING && left > 1495s && left <= 1500s);
    Timer_Cancel();
    CHECK(Timer_Status(&left).state == TIMER_IDLE && left == 0s);

    // An alarm, over the radio
    Fake([] { return s_player = PLAYER_STOPPED; });
    Fake([] { return s_radio = RADIO_PLAYING; });
    Set_Clock(At(2027, 1, 5, 5, 59, 59));
    const uint32_t list = Latest_Alarm().list;
    CHECK(Alarm_Add(7, 0, 0) == ALARM_OK);
    CHECK(Wait_For([list] { return Latest_Alarm().list != list; }));
    CHECK(Wait_For([] { return Fake([] { return s_has_file && s_file.rfind("7 0 0 1 ", 0) == 0; }); }));
    Settle();
    CHECK(!Plays_The_Alarm());
    Set_Clock(At(2027, 1, 5, 6, 0));
    CHECK(Wait_For(Plays_The_Alarm));
    CHECK(Wait_For([] { return Latest_Alarm().alarm && Latest_Alarm().hour == 7; }));
    CHECK(Fake([] { return s_radio == RADIO_STOPPED && s_wakes == 2; }));
    CHECK(Alarm_List().size() == 1 && Alarm_List()[0].ringing);
    CHECK(Wait_For([] { return Fake([] { return s_file.rfind("7 0 0 0 ", 0) == 0; }); }));  // Once only: off now

    Ringing_Snooze();
    CHECK(Wait_For([] { return Fake([] { return s_radio_plays == std::vector<size_t>{2}; }); }));
    CHECK(!Plays_The_Alarm());
    CHECK(Alarm_List()[0].snoozed && Alarm_List()[0].on);
    CHECK(Fake([] { return s_resumes == 1; }));  // The music was not playing

    CHECK(Alarm_Turn(Alarm_List()[0].id, false) == ALARM_OK);
    CHECK(Alarm_Change(Alarm_List()[0].id, 8, 30, 127) == ALARM_OK);
    CHECK(Wait_For([] { return Fake([] { return s_file.rfind("8 30 127 1 ", 0) == 0; }); }));
    CHECK(Shown().empty());
    uint32_t seconds = 0;
    CHECK(Alarm_Next(&seconds) && seconds == 90 * 60);
    CHECK(Alarm_TimeText(0, 5) == "12:05 AM" && Alarm_TimeText(12, 0) == "12:00 PM" && Alarm_TimeText(23, 59) == "11:59 PM");

    // A save that fails is told
    Fake([] { return s_saves_work = false; });
    CHECK(Alarm_Delete(Alarm_List()[0].id) == ALARM_OK);
    std::string message;
    CHECK(Wait_For([&message] { return !(message = Shown()).empty(); }));
    CHECK(message.rfind("Alarms not saved", 0) == 0);
    CHECK(Alarm_List().empty() && !Alarm_Next(&seconds));
    Fake([] { return s_saves_work = true; });

    // Music on headphones that disconnect while it rings does not go on from the speaker
    Fake([] { return s_radio = RADIO_STOPPED; });
    for (const bool stay : {false, true}) {
        Fake([] { return s_player = PLAYER_PLAYING; });
        Fake([] { return s_headphones = true; });
        const int resumes = Fake([] { return s_resumes; });
        CHECK(Timer_Start(1));
        CHECK(Wait_For(Plays_The_Alarm));
        Fake([stay] { return s_headphones = stay; });
        Ringing_Stop();
        CHECK(Wait_For([] { return !Plays_The_Alarm() && !Latest_Alarm().timer; }));
        Settle();
        CHECK(Fake([] { return s_resumes; }) == resumes + (stay ? 1 : 0));
        CHECK(Fake([] { return s_player; }) == (stay ? PLAYER_PLAYING : PLAYER_PAUSED));
    }
    Fake([] { return s_headphones = false; });
    Fake([] { return s_resumes = 1; });

    // A shutdown ends the ringing for good, and starts no music
    Fake([] { return s_radio = RADIO_STOPPED; });
    Fake([] { return s_player = PLAYER_PLAYING; });
    CHECK(Timer_Start(1));
    CHECK(Wait_For(Plays_The_Alarm));
    Event shutdown = {EVENT_LOW_BATTERY, {}};
    shutdown.low_battery = {1, 0, true};
    Events_Publish(shutdown);
    CHECK(Wait_For([] { return !Plays_The_Alarm(); }));
    Settle();
    CHECK(!Plays_The_Alarm());
    CHECK(Fake([] { return s_resumes == 1; }));
    CHECK(!Latest_Alarm().alarm && !Latest_Alarm().timer);  // Or the ringing screen would stay
}

static bool Fades() {
    return Fake([] { return s_fade.has_value(); });
}

static bool Timer_Is_Over() {
    return Wait_For([] { return Timer_Status().state == TIMER_IDLE; });
}

static void Play_Music(uint32_t position = 0) {
    Fake([position] {
        s_player = PLAYER_PLAYING;
        s_position = position;
        s_loud_too_soon = false;
        return s_fades = 0;
    });
}

// Runs in a process of its own, because the other test of the service ends with a shutdown
static void The_service_stops_the_music_for_sleep() {
    printf("A sleep timer fades music out, pauses it, and has it as loud as before afterwards\n");
    Start_Service();
    Play_Music();
    CHECK(SleepTimer_Start(30) && !SleepTimer_Start(0));
    Settle();
    CHECK(!Fades());  // Only in the last 20 seconds
    CHECK(SleepTimer_Start(2));
    CHECK(Wait_For(Fades));
    CHECK(Fake([] { return *s_fade > 1500ms && *s_fade <= 2000ms && s_player == PLAYER_PLAYING; }));
    CHECK(Timer_Is_Over());
    CHECK(Wait_For([] { return Fake([] { return s_player == PLAYER_PAUSED; }); }));
    CHECK(Wait_For([] { return !Fades(); }));
    CHECK(Fake([] { return !s_loud_too_soon && s_fades == 1 && s_resumes == 0; }));
    CHECK(!Plays_The_Alarm() && Fake([] { return s_wakes == 0; }));  // Nothing rings, and the screen stays dark

    printf("It stays silent until the player has stopped, however long that takes\n");
    Play_Music();
    Fake([] { return s_slow_player = true; });
    CHECK(SleepTimer_Start(1) && Timer_Is_Over());
    Settle();
    CHECK(Fades());
    Fake([] { return s_player = PLAYER_PAUSED; });
    CHECK(Wait_For([] { return !Fades(); }));
    CHECK(Fake([] { return !s_loud_too_soon; }));
    Fake([] { return s_slow_player = false; });

    printf("The radio stops in the same way\n");
    Play_Music();
    Fake([] { return s_player = PLAYER_STOPPED; });
    Fake([] { return s_radio = RADIO_PLAYING; });
    CHECK(SleepTimer_Start(1));
    CHECK(Wait_For(Fades) && Timer_Is_Over());
    CHECK(Wait_For([] { return Fake([] { return s_radio == RADIO_STOPPED; }); }));
    CHECK(Wait_For([] { return !Fades(); }));
    CHECK(Fake([] { return !s_loud_too_soon && s_radio_plays.empty(); }));
    CHECK(!SleepTimer_StartForSong());

    printf("A station that is played at once afterwards is as loud as before\n");
    Fake([] { return s_radio = RADIO_PLAYING; });
    CHECK(!SleepTimer_StartForSong() && SleepTimer_Start(1));  // The radio has no songs that end
    CHECK(Wait_For([] { return Fake([] { return s_radio == RADIO_STOPPED; }); }));
    CHECK(Fades());
    Radio_Play(3);
    CHECK(Wait_For([] { return !Fades(); }, 3s));
    CHECK(Timer_Status().state == TIMER_IDLE && Fake([] { return s_radio == RADIO_PLAYING; }));
    Fake([] { return s_radio = RADIO_STOPPED; });

    printf("Cancelling and pausing give the volume back at once\n");
    Play_Music();
    CHECK(SleepTimer_Start(15) && Wait_For(Fades));
    Timer_Pause();
    CHECK(Wait_For([] { return !Fades(); }));
    Timer_Resume();
    CHECK(Wait_For(Fades));
    Timer_Cancel();
    CHECK(Wait_For([] { return !Fades(); }));
    CHECK(Fake([] { return s_player == PLAYER_PLAYING; }));

    printf("An alarm during a sleep timer rings, and the music comes back only if the timer still runs\n");
    Set_Clock(At(2027, 1, 5, 5, 59, 59));
    CHECK(Alarm_Add(7, 0, 127) == ALARM_OK && SleepTimer_Start(60));
    Settle();
    Set_Clock(At(2027, 1, 5, 6, 0));
    CHECK(Wait_For(Plays_The_Alarm));
    CHECK(Fake([] { return s_player == PLAYER_PAUSED; }));
    Ringing_Stop();
    CHECK(Wait_For([] { return Fake([] { return s_player == PLAYER_PLAYING && s_resumes == 1; }); }));
    CHECK(Timer_Status().state == TIMER_RUNNING && Timer_Status().end == TIMER_STOPS_MUSIC);
    CHECK(SleepTimer_Start(1));
    Set_Clock(At(2027, 1, 6, 5, 59, 59));
    Settle();
    Set_Clock(At(2027, 1, 6, 6, 0));
    CHECK(Wait_For(Plays_The_Alarm) && Timer_Is_Over());
    CHECK(Plays_The_Alarm() && Latest_Alarm().alarm);  // It rings on
    Settle();
    Ringing_Stop();
    CHECK(Wait_For([] { return !Plays_The_Alarm(); }));
    Settle();
    CHECK(Fake([] { return s_resumes == 1 && s_player == PLAYER_PAUSED && !s_fade; }));

    printf("An alarm at the moment that the music stops does not start it again, and rings\n");
    Play_Music();
    Fake([] { return s_slow_player = true; });
    CHECK(SleepTimer_Start(1) && Timer_Is_Over());
    Set_Clock(At(2027, 1, 7, 6, 0));
    CHECK(Wait_For(Plays_The_Alarm));
    Fake([] { return s_slow_player = false; });
    Settle();
    Ringing_Stop();
    CHECK(Wait_For([] { return !Plays_The_Alarm(); }));
    Settle();
    CHECK(Fake([] { return s_resumes == 1 && s_player == PLAYER_PAUSED; }));
    CHECK(Alarm_Delete(Alarm_List()[0].id) == ALARM_OK);

    printf("For the end of the song, the player stops there and the end of the song fades\n");
    CHECK(!SleepTimer_StartForSong());  // Nothing plays
    Play_Music(100);
    CHECK(SleepTimer_StartForSong());
    CHECK((Timer_Status() == TimerEvent{TIMER_RUNNING, SONG_SECONDS, 100, TIMER_STOPS_AFTER_SONG}));
    CHECK(Wait_For(Player_StopsAfterSong));
    CHECK(!Fades());
    Fake([] { return s_position = 181; });
    CHECK(Wait_For(Fades));
    CHECK(Fake([] { return *s_fade == 19s; }));
    CHECK(Timer_Status().left == 19);
    Fake([] { return s_position = 50; });  // Back in the song, or another one
    CHECK(Wait_For([] { return !Fades(); }));
    Fake([] { return s_position = 190; });
    CHECK(Wait_For(Fades));
    Fake([] { return s_position = 183; });
    CHECK(Wait_For([] { return Fake([] { return s_fade == 17s; }); }));
    Fake([] { return s_position = 195; });  // Forward, so it ends sooner
    CHECK(Wait_For([] { return Fake([] { return s_fade == 5s; }); }));
    const int fades = Fake([] { return s_fades; });
    std::this_thread::sleep_for(2s);  // The card is slow, so the song stands still. It gets no louder
    CHECK(Fake([] { return s_fades; }) == fades && Fades());
    Fake([] { return s_player = PLAYER_PAUSED; });  // By the user, who then hears it as before
    CHECK(Wait_For([] { return !Fades(); }));
    CHECK(Timer_Status().state == TIMER_RUNNING && Player_StopsAfterSong());
    Play_Music(195);
    CHECK(Wait_For(Fades));
    Fake([] { return s_stop_after_song = false; });  // The song is over, and the player says so a little later
    CHECK(Timer_Is_Over());
    CHECK(Fades());
    Fake([] { return s_player = PLAYER_PAUSED; });
    CHECK(Wait_For([] { return !Fades(); }));
    CHECK(Fake([] { return !s_loud_too_soon && s_resumes == 1; }));

    printf("It is over too when it is cancelled, or when there is no song any more\n");
    Play_Music(100);
    CHECK(SleepTimer_StartForSong() && Wait_For(Player_StopsAfterSong));
    Timer_Cancel();
    CHECK(Wait_For([] { return !Player_StopsAfterSong(); }));
    CHECK(SleepTimer_StartForSong() && Wait_For(Player_StopsAfterSong));
    CHECK(Timer_Start(1000));  // The usual timer in its place
    CHECK(Wait_For([] { return !Player_StopsAfterSong(); }));
    CHECK(Timer_Status().state == TIMER_RUNNING && Timer_Status().end == TIMER_RINGS);
    for (const bool radio : {false, true}) {
        Play_Music(100);
        CHECK(SleepTimer_StartForSong() && Wait_For(Player_StopsAfterSong));
        Fake([radio] {
            s_player = radio ? PLAYER_PAUSED : PLAYER_STOPPED;
            s_radio = radio ? RADIO_PLAYING : RADIO_STOPPED;
            return 0;
        });
        CHECK(Timer_Is_Over() && !Player_StopsAfterSong());
        Settle();
        CHECK(Fake([radio] { return !radio || s_radio == RADIO_PLAYING; }));  // Nobody asked to stop that
    }
}

static void A_missed_alarm_is_told_after_a_restart(bool hour_24) {
    printf("After a restart, a missed alarm is told and not rung\n");
    SETTING_HOUR_24.Set(hour_24);
    // Set yesterday at noon UTC, when the clock showed an hour more
    const std::string kept = std::to_string(static_cast<long long>(At(2027, 1, 4, 12, 0))) + " " +
                             std::to_string(static_cast<long long>(At(2027, 1, 4, 13, 0)));
    s_file = "7 0 0 1 " + kept + "\n8 30 127 1 " + kept + "\n";
    s_has_file = true;
    Start_Service();
    CHECK(Alarm_List().size() == 2 && Alarm_List()[0].on);
    Settle();
    CHECK(Shown().empty() && !Plays_The_Alarm());  // Not before the time is known
    Set_Clock(At(2027, 1, 5, 6, 30));
    std::string message;
    CHECK(Wait_For([&message] { return !(message = Shown()).empty(); }));
    CHECK(message == (hour_24 ? "Missed alarm: The 7:00 alarm did not ring." : "Missed alarm: The 7:00 AM alarm did not ring."));
    Settle();
    CHECK(!Plays_The_Alarm() && Fake([] { return s_wakes == 0; }));
    CHECK(!Alarm_List()[0].on && Alarm_List()[1].on);
    CHECK(Fake([] { return s_file.rfind("7 0 0 0 ", 0) == 0; }));
}

static void Unreadable_alarms_are_not_written_over() {
    printf("Alarms that could not be read are not written over\n");
    s_unreadable = true;
    Set_Clock(At(2027, 1, 5, 6, 30));
    Start_Service();
    CHECK(Alarm_Add(9, 0, 0) == ALARM_OK);  // Works until the restart
    std::string message;
    CHECK(Wait_For([&message] { return !(message = Shown()).empty(); }));
    CHECK(message.rfind("Alarms not saved", 0) == 0);
    Settle();
    CHECK(Fake([] { return s_saves == 0; }) && Alarm_List().size() == 1);
}

int main(int argc, char** argv) {
    g_started = true;
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "restart" || mode == "restart_24_hour") {
        A_missed_alarm_is_told_after_a_restart(mode == "restart_24_hour");
    } else if (mode == "sleep") {
        The_service_stops_the_music_for_sleep();
    } else if (mode == "unreadable") {
        Unreadable_alarms_are_not_written_over();
    } else {
        Alarms_are_refused_without_the_time();
        A_once_only_alarm_rings_once();
        It_repeats_on_the_chosen_days();
        It_snoozes_and_stops_by_itself();
        Two_alarms_at_once();
        Missed_alarms_are_reported_not_rung();
        The_clock_is_corrected();
        The_zone_moves_west();
        The_zone_moves_while_it_is_off();
        A_time_that_the_clock_shows_again();
        Daylight_saving_starts();
        Daylight_saving_ends();
        It_says_how_long_until_the_next_one();
    How_long_until_the_next_one_is_right_at_once();
        Alarms_are_kept_as_text();
        The_timer_counts_down();
        The_timer_and_an_alarm_at_once();
        A_sleep_timer_stops_the_music_and_does_not_ring();
        The_service_rings_and_gives_the_sound_back();
    }
    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures.load());
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The service's task never ends
}
