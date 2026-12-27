/**
 * The to-do list itself: its items, when their ticks clear, which days the whole list was finished, and how all of that
 * is saved. For TodoService.cpp and its tests only, everything else uses TodoService.h.
 *
 * Ticks belong to a day of local time. Once the date is another one, they clear if it is a later one. An earlier one
 * means that the time or the time zone was wrong or has changed, so the ticks stay, and belong to that date from then
 * on. That way they still clear at the next midnight.
 *
 * Until the date is known, nothing clears. A tick made then is kept if it turns out to have been made today.
 *
 * A day counts as finished when a tick or a deletion leaves every item ticked. Unticking one of those takes that back.
 * Adding an item does not, and neither does unticking one that was ticked after the day was finished, so that a wrong
 * tap loses nothing. If a list is finished before the date is known, the day is recorded once it is, unless ticks then
 * clear.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "TodoService.h"

class TodoList {
    public:
        using Day = std::chrono::sys_days;

        const std::vector<Todo>& Items() const { return items; }
        const std::vector<Day>& FinishedDays() const { return finished; }  // Oldest first

        // Each of these returns false if nothing changed. `up` is a time that never jumps, such as since the start
        bool Add(const std::string& text);
        bool Edit(uint32_t id, const std::string& text);  // A text with nothing to show removes the item
        bool Remove(uint32_t id);
        bool SetTicked(uint32_t id, bool ticked, std::chrono::seconds up);

        // The date of local time, and how long ago its midnight was. Call it whenever the time is known, at least once
        // a second, and before a change. True if there is something new to save, and `ticks_cleared` if ticks went
        bool SetToday(Day today, std::chrono::seconds since_midnight, std::chrono::seconds up,
                      bool* ticks_cleared = nullptr);

        std::string Format() const;
        // Replaces everything. False, and nothing changes, if this is not a saved list, such as one from newer firmware
        bool Parse(const std::string& contents);

    private:
        struct Unknown {
            uint32_t id;
            std::chrono::seconds up;  // When it was ticked
        };

        std::vector<Todo>::iterator Find(uint32_t id);
        bool AllTicked() const;
        bool Is_Finished(Day finished_day) const;
        void Record(Day day_finished);
        void Forget(Day day_not_finished);
        void Finish_If_All_Ticked();

        std::vector<Todo> items;
        std::vector<Day> finished;
        std::optional<Day> day;    // Of the ticks. Empty until the date was known once
        std::optional<Day> today;  // Empty while the date is unknown
        std::vector<Unknown> unknown;  // Ticks made while it was
        std::vector<uint32_t> extra;   // Ids of items ticked when their day was finished already
        bool finished_unknown = false;  // The list was finished while the date was unknown
        uint32_t last_id = 0;
};
