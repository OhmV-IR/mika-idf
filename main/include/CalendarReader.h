/**
 * Reads a calendar in the iCalendar format (RFC 5545), as the private links of Google Calendar and Outlook give it, and
 * keeps the events of the next two weeks.
 *
 * A calendar can have years of events, so it is never in memory as a whole: it is read piece by piece, and what does not
 * matter is forgotten at once. All of it takes about 70 KB of PSRAM, and less than 400 KB for the strangest calendar.
 *
 *     CalendarReader reader(now, zones);
 *     while (there is more) reader.Take(piece);
 *     reader.Finish(&events);
 *
 * Read are repeating events, also with single ones that were moved, changed or cancelled, events that take whole days, and
 * the time zones of the file. "Calendar" in docs/feature-design.md says what is left out.
 *
 * Uses only standard C++, so tests/ can run it on a PC. Throws std::bad_alloc if there is too little memory.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>

#include "PsramAllocator.h"

struct CalendarEvent {
    // UTC. For whole days: midnight of the first day, and of the day after the last, as if UTC were the local time
    int64_t start, end;
    bool all_day;
    char name[96];  // UTF-8, and never empty
};

constexpr int CALENDAR_DAYS = 14;         // How far ahead events are kept
constexpr size_t CALENDAR_MOST_EVENTS = 128;  // The soonest. An event that repeats counts each time

// The time zones of the firmware
class CalendarZones {
    public:
        virtual bool Knows(const std::string& zone) = 0;
        // How many seconds local time there is ahead of UTC. An empty name is the zone of the device
        virtual int32_t SecondsAhead(const std::string& zone, time_t utc) = 0;

    protected:
        ~CalendarZones() = default;
};

// ---- Repeating ----

struct CalendarRule {
    enum Every : uint8_t { DAY, WEEK, MONTH, YEAR };
    struct Weekday {
        int8_t which;     // Such as 2 for the second and -1 for the last one of the month or year. 0 for all
        uint8_t weekday;  // 0 is Sunday
    };
    Every every = DAY;
    uint8_t week_start = 1;
    uint16_t interval = 1;
    uint32_t count = 0;  // 0 for no limit
    uint16_t months = 0;  // A bit for each, January is 1 << 1. 0 for all
    PsramString until;    // As in the file, or empty
    PsramVector<Weekday> weekdays;
    PsramVector<int8_t> month_days;  // Negative ones count from the end
    PsramVector<int16_t> positions;  // Which of the days that a period has. The same
};

// Empty if the rule is wrong or has a part that is not supported, such as every hour
std::optional<CalendarRule> Calendar_ParseRule(std::string_view text);

// ---- Reading ----

class CalendarReader {
    public:
        CalendarReader(time_t now, CalendarZones& zones);

        // False if this is no calendar. The rest is then not needed
        bool Take(std::string_view piece);

        // Once all was taken. False if it is not complete. The events are in the order of their start
        bool Finish(PsramVector<CalendarEvent>* events);

        // It is something else, such as a web page. Known at the latest after Finish
        bool NoCalendar() const { return wrong; }

        // How many events have a rule that is not supported, so that only their first time is known
        uint32_t NotSupported() const { return not_supported; }

    private:
        enum Part : uint8_t { CALENDAR, EVENT, ZONE, OBSERVANCE, OTHER };

        // The time when a zone of the file changes, once or every year
        struct Observance {
            int64_t start = 0;  // What the clock shows then
            int32_t from = 0, to = 0;
            std::optional<CalendarRule> rule;
            PsramVector<int64_t> dates;
        };
        struct OwnZone {
            PsramString name;
            PsramVector<Observance> observances;
        };
        // Either known by name, or one of the file
        struct ZoneRef {
            std::string name;
            int own = -1;
        };
        struct Moment {
            int64_t wall = 0;  // What the clock there shows, in seconds since 1970 as if it were UTC
            bool date_only = false;
            bool utc = false;
            ZoneRef zone;
        };
        struct Property {
            std::string_view name, value, zone;
        };
        struct Found {
            CalendarEvent event;
            uint64_t uid;
            int64_t original;  // When it starts by the rule
            bool repeats;
        };
        struct Change {  // One time of a repeating event has an event of its own, or is cancelled
            uint64_t uid;
            int64_t original;
        };
        struct Draft {  // The event that is being read
            uint64_t uid = 0;
            std::optional<Moment> start, end;
            std::optional<int64_t> duration;
            std::optional<int64_t> original;
            PsramString rule;
            PsramVector<int64_t> also, except;
            PsramString name;
            bool cancelled = false;
        };

        void Line();
        void Read(const Property& property);
        void Begin(std::string_view what);
        void End();
        void Event_Property(const Property& property);
        void Observance_Property(const Property& property);
        void Event_Done();
        void Repeat(const CalendarRule& rule, const Moment& start, int64_t duration);
        void Add(int64_t start, int64_t duration, bool all_day, bool repeats);

        ZoneRef Zone_Of(std::string_view name);
        int32_t Ahead(const ZoneRef& zone, int64_t utc);
        int32_t Own_Ahead(const OwnZone& zone, int64_t utc);
        std::optional<Moment> Parse_Moment(std::string_view text, std::string_view zone);
        int64_t Key(const Moment& moment);  // The start of an event as in CalendarEvent
        void Keep_Dates(const Property& property, PsramVector<int64_t>* dates);

        const int64_t first, last;  // The time that matters, in UTC
        CalendarZones& zones;

        PsramString line;
        bool line_ended = false;  // It goes on if the next one starts with a space
        bool started = false, wrong = false, complete = false;
        Part parts[8] = {};
        int depth = 0;

        Draft draft;
        PsramVector<OwnZone> own_zones;
        PsramVector<Found> found;
        PsramVector<Change> changes;
        size_t observance_count = 0, zone_date_count = 0;  // Of all zones
        uint32_t work = 0;  // So that a strange calendar cannot keep the processor busy for long
        uint32_t not_supported = 0;
};
