/**
 * When to ring: the alarms, the countdown timer, snoozing and stopping by itself. Only AlarmService.cpp and the tests use
 * the class. Everything else uses AlarmService.h, which takes the types from here.
 *
 * Nothing here reads a clock: the caller passes the time in. Alarms follow the time of day, which is UTC and turned into
 * local time by the function given. The timer, snoozing and how long it rings follow steady_clock, which setting
 * the clock leaves alone.
 *
 * Uses only standard C++, so tests/ can run it on a PC. Not safe from several tasks.
 */
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

#include "Events.h"

constexpr size_t ALARM_MOST = 10;
constexpr uint32_t TIMER_LONGEST_SECONDS = 24 * 60 * 60;
#if CONFIG_MIKA_ALARMS
constexpr std::chrono::minutes ALARM_SNOOZE_FOR(CONFIG_MIKA_SNOOZE_MINUTES);
#endif
#if FEATURE_RINGING
constexpr std::chrono::minutes ALARM_RINGS_FOR(CONFIG_MIKA_ALARM_RINGS_MINUTES);  // Then it stops by itself
#endif
constexpr std::chrono::minutes TIMER_OFFERED_FOR(10);  // It stays TIMER_FINISHED for at least this long
#if CONFIG_MIKA_SLEEP_TIMER
constexpr std::chrono::seconds SLEEP_FADE_FOR(CONFIG_MIKA_SLEEP_FADE_SECONDS);  // The last part of a sleep timer
#endif

struct Alarm {
    uint32_t id;     // Never 0. A new one for each alarm after each restart
    uint8_t hour;    // 0 to 23, local time
    uint8_t minute;
    uint8_t days;    // Bit 0 for Monday to bit 6 for Sunday, as UI_ALARM_DAY. 0: once only
    bool on;         // Also while it rings or is snoozed. A once-only alarm turns off after that
    bool ringing;
    bool snoozed;
    bool operator==(const Alarm&) const = default;
};

enum AlarmResult : uint8_t {
    ALARM_OK,
    ALARM_NO_TIME,      // Refused, because the time of day is unknown
    ALARM_FULL,         // There are ALARM_MOST already
    ALARM_INVALID,      // No such alarm, time or day
    ALARM_UNAVAILABLE,  // The service did not start, or is still loading the alarms
};

class AlarmLogic {
    public:
        using Time = std::chrono::steady_clock::time_point;
        using ToLocal = struct tm (*)(time_t utc);

        explicit AlarmLogic(ToLocal to_local) : to_local(to_local) {}

        // `utc` is the time of day, or nothing while it is unknown. Then alarms can only be turned off and removed
        AlarmResult Add(int hour, int minute, int days, std::optional<time_t> utc);
        AlarmResult Change(uint32_t id, int hour, int minute, int days, std::optional<time_t> utc);  // Also turns it on
        AlarmResult Turn(uint32_t id, bool on, std::optional<time_t> utc);
        AlarmResult Remove(uint32_t id);
        std::vector<Alarm> List() const;

        // How long until the next alarm rings, or nothing if none is on. A snoozed one counts too
        std::optional<std::chrono::seconds> UntilNext(std::optional<time_t> utc, Time now) const;

        // False for 0 seconds or more than TIMER_LONGEST_SECONDS. Replaces the timer there was
        bool StartTimer(uint32_t seconds, Time now, TimerEnd end = TIMER_RINGS);
        // The same, with TIMER_STOPS_AFTER_SONG. It runs until EndSong. SetSong says how long the song is and how much of
        // it is left. Both do nothing with any other timer
        void StartSongTimer(uint32_t seconds, uint32_t left);
        void SetSong(uint32_t seconds, uint32_t left);
        void EndSong();
        void PauseTimer(Time now);  // Not one that waits for the end of a song
        void ResumeTimer(Time now);
        void CancelTimer();
        TimerEvent Timer(Time now) const;
        std::chrono::steady_clock::duration TimerLeft(Time now) const;  // Not rounded, as Timer does

        // What is ringing, alarms and timer. Stop ends it. Snooze brings the alarms back later, and ends the timer
        void Stop();
        void Snooze(Time now);

        // Call it often. It starts and ends the ringing, and returns the alarms that were missed: those whose time passed
        // while nothing could ring them. They are not rung.
        std::vector<Alarm> Update(std::optional<time_t> utc, Time now);

        // True once, after a timer with TIMER_STOPS_MUSIC came to its end
        bool TakeMusicStop();

        bool AlarmRinging() const;
        bool TimerRinging() const { return timer_state == TIMER_RINGING; }
        uint32_t Starts() const { return starts; }  // Grows each time something starts to ring
        uint8_t RingingHour() const { return ringing_hour; }  // Of the alarm that started last
        uint8_t RingingMinute() const { return ringing_minute; }

        // The alarms as text, to keep over a restart, and back. Load is for an empty list
        std::string Format() const;
        void Load(const std::string& text);

    private:
        struct Entry {
            uint32_t id;
            uint8_t hour;
            uint8_t minute;
            uint8_t days;
            bool enabled;   // For its next time. A once-only one is off already while it rings
            // It has been seen to up to here: the time, and what the local clock showed then. Its next time is after both,
            // so that a move to a zone further west does not put a time between `since` and now that was never due
            time_t since;
            int64_t since_wall;  // As Wall gives it
            bool ringing;
            bool snoozed;
            Time until;     // When the ringing or the snooze ends
        };

        Entry* Find(uint32_t id);
        void EndTimer();  // If it rings
        void See_To(Entry& entry, time_t utc) const;  // Sets `since` and `since_wall`
        void Ring(Entry& entry, Time now);
        // The first time after `after` that the local clock shows this time, on one of the days, and later than it showed
        // at `since_wall`
        time_t Next(const Entry& entry, time_t after) const;
        time_t Instant(int64_t wall) const;
        int64_t Wall(time_t utc) const;

        const ToLocal to_local;
        std::vector<Entry> alarms;
        uint32_t last_id = 0;
        bool time_was_known = false;

        bool FollowsSong() const { return timer_state == TIMER_RUNNING && timer_end == TIMER_STOPS_AFTER_SONG; }

        TimerState timer_state = TIMER_IDLE;
        TimerEnd timer_end = TIMER_RINGS;
        bool music_stop = false;
        uint32_t timer_seconds = 0;
        std::chrono::steady_clock::duration timer_left = {};  // While paused, or of the song
        Time timer_until = {};  // When it ends, stops ringing, or is no longer offered again

        uint32_t starts = 0;
        uint8_t ringing_hour = 0;
        uint8_t ringing_minute = 0;
};
