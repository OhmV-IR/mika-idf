/**
 * The messages that the device leaves for the user: when each one comes, which are kept, and how that is saved. For
 * MailboxService.cpp and its tests only, everything else uses MailboxService.h. The wording is in ui/ui_message_texts.h.
 *
 * - The to-do list: at the first look at a day on which it is finished. So one that was finished just before the clock
 *   got the time still counts that day.
 * - Bedtime and Thursday afternoon: when the clock passes that time while the device looks. A clock that is set forward
 *   past it by up to MOST_LATE still brings the message. Anything else that was passed unseen is left out: while the
 *   device was off, the time was unknown, or the clock was in another time zone.
 * - Each comes once for its day. That is remembered also after a restart, and when the clock goes back up to a day,
 *   such as after a change of time zone.
 * - While messages are turned off, what would bring one counts as passed. The colours are unlocked all the same.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "MailboxService.h"

// Otherwise the 7 days only bring their message, which then says nothing about colours
#if CONFIG_MIKA_COLOURS_EARNED
constexpr bool COLOURS_EARNED = true;
#else
constexpr bool COLOURS_EARNED = false;
#endif

enum class MailKind : uint8_t { TODO_DONE, COLOURS, SEVEN_AGAIN, BEDTIME, THURSDAY };

struct Mail {
    uint32_t id;  // Stays the same until a restart
    MailKind kind;
    int minute;   // BEDTIME: the time that was set, in minutes since midnight
    bool unread;
};

class Mailbox {
    public:
        using Day = std::chrono::sys_days;
        using LocalTime = std::chrono::sys_seconds;  // What the local clock shows, as if it were UTC

        static constexpr std::chrono::minutes MOST_LATE{10};

        // Call it once a minute, and when the to-do list or a setting changed. `now` is empty while the time is unknown.
        // `finished` is Todo_FinishedDays, and `bedtime` in minutes since midnight. True if there is something new to save
        bool Update(std::optional<LocalTime> now, const std::vector<Day>& finished, bool turned_on, int bedtime);

        bool MarkRead();  // All of them. False if they were

        const std::vector<Mail>& Mails() const { return mails; }  // Oldest first
        int Unread() const;
        bool ColoursUnlocked() const { return unlocked; }  // Never goes back to false

        std::string Format() const;
        // Replaces everything. False, and nothing changes, if this was not saved by Format, such as by newer firmware
        bool Parse(const std::string& contents);

    private:
        // Whether the clock passed this minute of the day since the last look. If so, `day` gets the day of that
        bool Passed(LocalTime now, int minute, Day* day) const;
        void Add(MailKind kind, bool turned_on, int minute = 0);
        void Check_Todo(Day today, const std::vector<Day>& finished, bool turned_on);

        std::vector<Mail> mails;
        uint32_t last_id = 0;
        std::optional<LocalTime> last;  // The last look with a known time
        bool unlocked = false;

        // The last day for which each one came, or would have if messages were on
        std::optional<Day> todo_day, seven_day, bedtime_day, thursday_day;
};

std::string Mailbox_Text(const Mail& mail, bool hour_24);
