#include "AlarmLogic.h"

#include <algorithm>
#include <sstream>
#include <utility>

using std::chrono::steady_clock;
using std::chrono::sys_days;

static constexpr int64_t DAY = 24 * 60 * 60;

// How late an alarm may still ring. When the time becomes known, after a restart, hardly at all: it was missed. Later the
// device was on all along, and only a correction of the clock can have skipped a few minutes
static constexpr time_t LATE_AT_START = 60;
static constexpr time_t LATE_WHILE_ON = 10 * 60;

// Setting the clock back by more than this makes times that had passed come again
static constexpr time_t SET_BACK = 10 * 60;

static bool Is_Valid(int hour, int minute, int days) {
    return hour >= 0 && hour < 24 && minute >= 0 && minute < 60 && days >= 0 && days < 128;
}

// What the local clock shows, in seconds since 1970 as if it were UTC
int64_t AlarmLogic::Wall(time_t utc) const {
    const struct tm local = to_local(utc);
    const sys_days date = std::chrono::year(local.tm_year + 1900) / (local.tm_mon + 1) / local.tm_mday;
    return date.time_since_epoch().count() * DAY + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
}

// When the local clock shows `wall`. The first time, if it does so twice, as when daylight saving ends. If it never
// does, as when it starts, the moment that the clock jumps over it. mktime leaves both open, so it is not used
time_t AlarmLogic::Instant(int64_t wall) const {
    // What the clock is ahead of UTC a day before and after, which is the same unless it changes in between
    const int64_t before = Wall(static_cast<time_t>(wall - DAY)) - (wall - DAY);
    const int64_t after = Wall(static_cast<time_t>(wall + DAY)) - (wall + DAY);
    time_t first = static_cast<time_t>(wall - std::max(before, after));
    time_t last = static_cast<time_t>(wall - std::min(before, after));
    if (Wall(first) == wall) {
        return first;
    }
    while (first < last) {  // For the first moment at which the clock shows this time or a later one
        const time_t middle = first + (last - first) / 2;
        if (Wall(middle) >= wall) {
            last = middle;
        } else {
            first = middle + 1;
        }
    }
    return first;
}

time_t AlarmLogic::Next(const Entry& entry, time_t after) const {
    const int64_t today = std::max(Wall(after), entry.since_wall) / DAY;
    for (int64_t day = today; day < today + 8; day++) {
        const std::chrono::weekday weekday{sys_days(std::chrono::days(static_cast<int>(day)))};
        if (entry.days != 0 && (entry.days >> (weekday.iso_encoding() - 1) & 1) == 0) {
            continue;
        }
        const int64_t wall = day * DAY + entry.hour * 3600 + entry.minute * 60;
        if (wall <= entry.since_wall) {
            continue;
        }
        const time_t at = Instant(wall);
        if (at > after) {
            return at;
        }
    }
    return Instant((today + 8) * DAY);  // Not reached: there is such a day within a week
}

AlarmLogic::Entry* AlarmLogic::Find(uint32_t id) {
    const auto found = std::find_if(alarms.begin(), alarms.end(), [id](const Entry& entry) { return entry.id == id; });
    return found != alarms.end() ? &*found : nullptr;
}

void AlarmLogic::See_To(Entry& entry, time_t utc) const {
    entry.since = utc;
    entry.since_wall = Wall(utc);
}

AlarmResult AlarmLogic::Add(int hour, int minute, int days, std::optional<time_t> utc) {
    if (!utc) {
        return ALARM_NO_TIME;
    }
    if (!Is_Valid(hour, minute, days)) {
        return ALARM_INVALID;
    }
    if (alarms.size() >= ALARM_MOST) {
        return ALARM_FULL;
    }
    alarms.push_back({++last_id, static_cast<uint8_t>(hour), static_cast<uint8_t>(minute), static_cast<uint8_t>(days),
                      true, *utc, Wall(*utc), false, false, {}});
    return ALARM_OK;
}

AlarmResult AlarmLogic::Change(uint32_t id, int hour, int minute, int days, std::optional<time_t> utc) {
    if (!utc) {
        return ALARM_NO_TIME;
    }
    Entry* const entry = Find(id);
    if (entry == nullptr || !Is_Valid(hour, minute, days)) {
        return ALARM_INVALID;
    }
    *entry = {id, static_cast<uint8_t>(hour), static_cast<uint8_t>(minute), static_cast<uint8_t>(days), true, *utc,
              Wall(*utc), false, false, {}};
    return ALARM_OK;
}

AlarmResult AlarmLogic::Turn(uint32_t id, bool on, std::optional<time_t> utc) {
    if (on && !utc) {
        return ALARM_NO_TIME;
    }
    Entry* const entry = Find(id);
    if (entry == nullptr) {
        return ALARM_INVALID;
    }
    if (!on) {
        entry->enabled = entry->ringing = entry->snoozed = false;
    } else if (!entry->enabled && !entry->ringing && !entry->snoozed) {
        entry->enabled = true;
        See_To(*entry, *utc);
    }
    return ALARM_OK;
}

AlarmResult AlarmLogic::Remove(uint32_t id) {
    const Entry* const entry = Find(id);
    if (entry == nullptr) {
        return ALARM_INVALID;
    }
    alarms.erase(alarms.begin() + (entry - alarms.data()));
    return ALARM_OK;
}

std::vector<Alarm> AlarmLogic::List() const {
    std::vector<Alarm> list;
    list.reserve(alarms.size());
    for (const Entry& entry : alarms) {
        list.push_back({entry.id, entry.hour, entry.minute, entry.days,
                        entry.enabled || entry.ringing || entry.snoozed, entry.ringing, entry.snoozed});
    }
    return list;
}

std::optional<std::chrono::seconds> AlarmLogic::UntilNext(std::optional<time_t> utc, Time now) const {
    // As Update will leave it. It may not have seen yet that the time became known or that the clock was set
    AlarmLogic updated = *this;
    updated.Update(utc, now);
    std::optional<std::chrono::seconds> soonest;
    const auto count = [&soonest](std::chrono::seconds left) {
        left = std::max(left, std::chrono::seconds(0));
        soonest = soonest ? std::min(*soonest, left) : left;
    };
    for (const Entry& entry : updated.alarms) {
        if (entry.snoozed) {
            count(std::chrono::ceil<std::chrono::seconds>(entry.until - now));
        }
        if (utc && entry.enabled) {
            count(std::chrono::seconds(Next(entry, entry.since) - *utc));
        }
    }
    return soonest;
}

bool AlarmLogic::StartTimer(uint32_t seconds, Time now, TimerEnd end) {
    if (seconds == 0 || seconds > TIMER_LONGEST_SECONDS) {
        return false;
    }
    timer_state = TIMER_RUNNING;
    timer_seconds = seconds;
    timer_until = now + std::chrono::seconds(seconds);
    timer_end = end;
    return true;
}

void AlarmLogic::StartSongTimer(uint32_t seconds, uint32_t left) {
    timer_state = TIMER_RUNNING;
    timer_end = TIMER_STOPS_AFTER_SONG;
    SetSong(seconds, left);
}

void AlarmLogic::SetSong(uint32_t seconds, uint32_t left) {
    if (FollowsSong()) {
        timer_seconds = seconds;
        timer_left = std::chrono::seconds(left);
    }
}

void AlarmLogic::EndSong() {
    if (FollowsSong()) {
        timer_state = TIMER_IDLE;
    }
}

bool AlarmLogic::TakeMusicStop() {
    return std::exchange(music_stop, false);
}

void AlarmLogic::PauseTimer(Time now) {
    if (timer_state == TIMER_RUNNING && !FollowsSong() && now < timer_until) {
        timer_state = TIMER_PAUSED;
        timer_left = timer_until - now;
    }
}

void AlarmLogic::ResumeTimer(Time now) {
    if (timer_state == TIMER_PAUSED) {
        timer_state = TIMER_RUNNING;
        timer_until = now + timer_left;
    }
}

void AlarmLogic::CancelTimer() {
    timer_state = TIMER_IDLE;
}

steady_clock::duration AlarmLogic::TimerLeft(Time now) const {
    if (timer_state == TIMER_RUNNING && !FollowsSong()) {
        return std::max(timer_until - now, steady_clock::duration::zero());
    }
    return timer_state == TIMER_PAUSED || FollowsSong() ? timer_left : steady_clock::duration::zero();
}

TimerEvent AlarmLogic::Timer(Time now) const {
    // Rounded up, so that 0 only shows at the end
    return {timer_state, timer_seconds,
            static_cast<uint32_t>(std::chrono::ceil<std::chrono::seconds>(TimerLeft(now)).count()), timer_end};
}

void AlarmLogic::EndTimer() {
    if (timer_state == TIMER_RINGING) {
        timer_state = TIMER_FINISHED;
        timer_until += TIMER_OFFERED_FOR;  // From when it would have stopped by itself
    }
}

void AlarmLogic::Ring(Entry& entry, Time now) {
    entry.ringing = true;
    entry.snoozed = false;
    entry.until = now + ALARM_RINGS_FOR;
    ringing_hour = entry.hour;
    ringing_minute = entry.minute;
    starts++;
}

bool AlarmLogic::AlarmRinging() const {
    return std::any_of(alarms.begin(), alarms.end(), [](const Entry& entry) { return entry.ringing; });
}

void AlarmLogic::Stop() {
    for (Entry& entry : alarms) {
        entry.ringing = false;
    }
    EndTimer();
}

void AlarmLogic::Snooze([[maybe_unused]] Time now) {
#if CONFIG_MIKA_ALARMS
    for (Entry& entry : alarms) {
        if (entry.ringing) {
            entry.ringing = false;
            entry.snoozed = true;
            entry.until = now + ALARM_SNOOZE_FOR;
        }
    }
#endif
    EndTimer();
}

std::vector<Alarm> AlarmLogic::Update(std::optional<time_t> utc, Time now) {
    std::vector<Alarm> missed;
    for (Entry& entry : alarms) {
        if (entry.ringing && now >= entry.until) {
            entry.ringing = false;
        }
        if (entry.snoozed && now >= entry.until) {
            Ring(entry, now);
        }
        if (!utc || !entry.enabled) {
            continue;
        }
        if (entry.since > *utc + SET_BACK) {
            See_To(entry, *utc);
        }
        // In another zone than the one last seen to, the local clock showed something else then
        const bool moved = Wall(entry.since) != entry.since_wall;
        const time_t due = Next(entry, entry.since);
        if (due > *utc) {
            // Go by this zone from here on: its clock may have yet to show a time that has rung
            if (moved) {
                See_To(entry, *utc);
            }
            continue;
        }
        const time_t late = time_was_known ? LATE_WHILE_ON : LATE_AT_START;
        // A repeating alarm can have been missed on earlier days, and be due just now too
        if (Next(entry, std::max(entry.since, *utc - late - 1)) <= *utc) {
            Ring(entry, now);
        }
        if (due < *utc - late) {
            missed.push_back({entry.id, entry.hour, entry.minute, entry.days, false, false, false});
        }
        See_To(entry, *utc);
        entry.enabled = entry.days != 0;
    }
    if (utc) {
        time_was_known = true;
    }

    if (timer_state == TIMER_RUNNING && timer_end == TIMER_STOPS_MUSIC && now >= timer_until) {
        timer_state = TIMER_IDLE;
        music_stop = true;
    } else if (timer_state == TIMER_RUNNING && timer_end == TIMER_RINGS && now >= timer_until) {
        timer_state = TIMER_RINGING;
        timer_until = now + ALARM_RINGS_FOR;
        starts++;
    } else if (timer_state == TIMER_RINGING && now >= timer_until) {
        EndTimer();
    } else if (timer_state == TIMER_FINISHED && now >= timer_until) {
        timer_state = TIMER_IDLE;
    }
    return missed;
}

// One line for each alarm: hour, minute, days, whether it is on, `since` and `since_wall`
std::string AlarmLogic::Format() const {
    std::ostringstream text;
    for (const Entry& entry : alarms) {
        text << int{entry.hour} << ' ' << int{entry.minute} << ' ' << int{entry.days} << ' ' << int{entry.enabled} << ' '
             << static_cast<long long>(entry.since) << ' ' << static_cast<long long>(entry.since_wall) << '\n';
    }
    return text.str();
}

void AlarmLogic::Load(const std::string& text) {
    std::istringstream lines(text);
    std::string line;
    while (alarms.size() < ALARM_MOST && std::getline(lines, line)) {
        std::istringstream words(line);
        int hour = 0;
        int minute = 0;
        int days = 0;
        int enabled = 0;
        long long since = 0;
        long long since_wall = 0;
        if (words >> hour >> minute >> days >> enabled >> since >> since_wall && Is_Valid(hour, minute, days) &&
            since >= 0 && since_wall >= 0) {
            alarms.push_back({++last_id, static_cast<uint8_t>(hour), static_cast<uint8_t>(minute),
                              static_cast<uint8_t>(days), enabled != 0, static_cast<time_t>(since), since_wall, false,
                              false, {}});
        }
    }
}
