#include "CalendarReader.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "LocalTime.h"

using std::chrono::days;
using std::chrono::sys_days;
using std::chrono::year_month_day;

static constexpr int64_t DAY = 24 * 60 * 60;
// A zone is at most this far from UTC, so what the clock shows there tells roughly when something is
static constexpr int64_t MARGIN = 2 * DAY;
// A single time that was moved can have started before the time that matters, and an event can last long
static constexpr int64_t LONGEST_PAST = 40 * DAY;

static constexpr size_t LONGEST_LINE = 32 * 1024;  // Only pictures and lists of thousands of days are longer
static constexpr size_t MOST_ZONES = 48;
static constexpr size_t MOST_OBSERVANCES = 256;  // Of all zones together
static constexpr size_t MOST_ZONE_DATES = 1024;  // Also
static constexpr size_t LONGEST_ZONE_NAME = 256;
static constexpr size_t LONGEST_RULE = 1024;
static constexpr size_t MOST_DATES = 512;  // Of one event, near the time that matters
static constexpr size_t MOST_CHANGES = 1024;
static constexpr uint32_t MOST_WORK = 200000;  // Days, weeks, months or years looked at, for all events together
static constexpr int LAST_YEAR = 2199;

// ---- Text ----

static char Lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

static bool Same(std::string_view text, std::string_view other) {
    return text.size() == other.size() &&
           std::equal(text.begin(), text.end(), other.begin(), [](char a, char b) { return Lower(a) == Lower(b); });
}

template <typename T>
static bool Parse_Number(std::string_view text, T* number) {
    if (!text.empty() && text[0] == '+') {
        text.remove_prefix(1);
    }
    const auto result = std::from_chars(text.data(), text.data() + text.size(), *number);
    return result.ec == std::errc() && result.ptr == text.data() + text.size() && !text.empty() && text[0] != '+';
}

// Calls `take` with each part between the separators. False if one of them was false
template <typename Take>
static bool Each(std::string_view text, char separator, Take take) {
    while (true) {
        const size_t end = text.find(separator);
        if (!take(text.substr(0, end))) {
            return false;
        }
        if (end == std::string_view::npos) {
            return true;
        }
        text.remove_prefix(end + 1);
    }
}

// The next letter of a UTF-8 text, and how many bytes it takes. 0 if it is none
static size_t Letter_At(std::string_view text, uint32_t* letter) {
    const auto first = static_cast<uint8_t>(text[0]);
    const size_t length = first < 0x80 ? 1 : first >= 0xC2 && first < 0xE0 ? 2 : first >= 0xE0 && first < 0xF0 ? 3
                          : first >= 0xF0 && first < 0xF5 ? 4 : 0;
    if (length == 0 || length > text.size()) {
        return 0;
    }
    *letter = length == 1 ? first : first & (0x7F >> length);
    for (size_t i = 1; i < length; i++) {
        const auto next = static_cast<uint8_t>(text[i]);
        if ((next & 0xC0) != 0x80) {
            return 0;
        }
        *letter = *letter << 6 | (next & 0x3F);
    }
    return length;
}

// Pictures such as emoji, and marks that cannot be seen. The fonts have none of them, and would show boxes
static bool Is_Picture(uint32_t letter) {
    return letter >= 0x1F000 || (letter >= 0x2190 && letter < 0x2C00) || (letter >= 0x200B && letter < 0x2010) ||
           (letter >= 0x2028 && letter < 0x202F) || (letter >= 0x2060 && letter < 0x2070) ||
           (letter >= 0xFE00 && letter < 0xFE10) || letter == 0xFEFF;
}

// The name of an event as one line. What does not fit is left out
static void Clean_Name(std::string_view text, char (&name)[sizeof(CalendarEvent::name)]) {
    size_t length = 0;
    bool space = false;
    while (!text.empty()) {
        if (text[0] == '\\' && text.size() > 1) {
            text.remove_prefix(1);
            if (Lower(text[0]) == 'n') {
                space = true;
                text.remove_prefix(1);
                continue;
            }
        }
        uint32_t letter = 0;
        const size_t bytes = Letter_At(text, &letter);
        if (bytes == 0) {
            text.remove_prefix(1);
            continue;
        }
        if (letter <= ' ' || letter == 0x7F) {
            space = true;
        } else if (!Is_Picture(letter)) {
            const size_t gap = space && length > 0 ? 1 : 0;
            if (length + gap + bytes >= sizeof(name)) {
                break;
            }
            if (gap > 0) {
                name[length++] = ' ';
            }
            memcpy(name + length, text.data(), bytes);
            length += bytes;
            space = false;
        }
        text.remove_prefix(bytes);
    }
    name[length] = '\0';
    if (length == 0) {
        snprintf(name, sizeof(name), "(No name)");
    }
}

static uint64_t Hash(std::string_view text) {
    uint64_t hash = 0xCBF29CE484222325;
    for (const char c : text) {
        hash = (hash ^ static_cast<uint8_t>(c)) * 0x100000001B3;
    }
    return hash;
}

// ---- Times ----

static int64_t Seconds(sys_days day) {
    return static_cast<int64_t>(day.time_since_epoch().count()) * DAY;
}

static sys_days Day_Of(int64_t wall) {
    return std::chrono::floor<days>(std::chrono::sys_seconds(std::chrono::seconds(wall)));
}

// 20261228, or 20261228T143000, or that with a Z for UTC
static bool Parse_Wall(std::string_view text, int64_t* wall, bool* date_only, bool* utc) {
    *utc = text.size() == 16 && Lower(text[15]) == 'z';
    if (*utc) {
        text.remove_suffix(1);
    }
    *date_only = text.size() == 8;
    if (!*date_only && (text.size() != 15 || Lower(text[8]) != 't')) {
        return false;
    }
    int year = 0;
    unsigned month = 0, day = 0, hour = 0, minute = 0, second = 0;
    if (!Parse_Number(text.substr(0, 4), &year) || !Parse_Number(text.substr(4, 2), &month) ||
        !Parse_Number(text.substr(6, 2), &day)) {
        return false;
    }
    if (!*date_only && (!Parse_Number(text.substr(9, 2), &hour) || !Parse_Number(text.substr(11, 2), &minute) ||
                        !Parse_Number(text.substr(13, 2), &second))) {
        return false;
    }
    const year_month_day date{std::chrono::year(year), std::chrono::month(month), std::chrono::day(day)};
    if (!date.ok() || year > LAST_YEAR || year < 0 || hour > 24 || minute > 59 || second > 60) {
        return false;
    }
    *wall = Seconds(sys_days(date)) + hour * 3600 + minute * 60 + second;
    return true;
}

// Such as P1DT2H30M or P2W, in seconds
static std::optional<int64_t> Parse_Duration(std::string_view text) {
    if (!text.empty() && (text[0] == '+' || text[0] == '-')) {
        if (text[0] == '-') {
            return std::nullopt;  // An event does not end before it starts
        }
        text.remove_prefix(1);
    }
    if (text.size() < 3 || Lower(text[0]) != 'p') {
        return std::nullopt;
    }
    int64_t total = 0;
    int64_t number = -1;
    for (const char letter : text.substr(1)) {
        if (letter >= '0' && letter <= '9') {
            number = std::max<int64_t>(number, 0) * 10 + (letter - '0');
            if (number > 10000000) {
                return std::nullopt;
            }
            continue;
        }
        if (Lower(letter) == 't') {
            continue;
        }
        const int64_t unit = Lower(letter) == 'w'   ? 7 * DAY
                             : Lower(letter) == 'd' ? DAY
                             : Lower(letter) == 'h' ? 3600
                             : Lower(letter) == 'm' ? 60
                             : Lower(letter) == 's' ? 1
                                                    : 0;
        if (unit == 0 || number < 0) {
            return std::nullopt;
        }
        total += number * unit;
        number = -1;
    }
    return total;
}

// Such as -0800 or +053000, in seconds
static bool Parse_Offset(std::string_view text, int32_t* offset) {
    if ((text.size() != 5 && text.size() != 7) || (text[0] != '+' && text[0] != '-')) {
        return false;
    }
    int hours = 0, minutes = 0, seconds = 0;
    if (!Parse_Number(text.substr(1, 2), &hours) || !Parse_Number(text.substr(3, 2), &minutes) ||
        (text.size() == 7 && !Parse_Number(text.substr(5, 2), &seconds)) || hours < 0 || minutes < 0 || seconds < 0) {
        return false;
    }
    *offset = (hours * 3600 + minutes * 60 + seconds) * (text[0] == '-' ? -1 : 1);
    return hours < 24;
}

// ---- Rules ----

static bool Parse_Weekday(std::string_view text, CalendarRule::Weekday* weekday) {
    static constexpr std::string_view NAMES[] = {"su", "mo", "tu", "we", "th", "fr", "sa"};
    if (text.size() < 2) {
        return false;
    }
    weekday->which = 0;
    if (text.size() > 2 && (!Parse_Number(text.substr(0, text.size() - 2), &weekday->which) || weekday->which == 0 ||
                            weekday->which < -53 || weekday->which > 53)) {
        return false;
    }
    for (uint8_t i = 0; i < 7; i++) {
        if (Same(text.substr(text.size() - 2), NAMES[i])) {
            weekday->weekday = i;
            return true;
        }
    }
    return false;
}

template <typename T>
static bool Parse_List(std::string_view text, int most, PsramVector<T>* numbers) {
    return Each(text, ',', [&](std::string_view part) {
        T number = 0;
        if (!Parse_Number(part, &number) || number == 0 || number > most || number < -most || numbers->size() > 400) {
            return false;
        }
        numbers->push_back(number);
        return true;
    });
}

std::optional<CalendarRule> Calendar_ParseRule(std::string_view text) {
    if (text.size() > LONGEST_RULE) {
        return std::nullopt;
    }
    CalendarRule rule;
    bool has_every = false;
    const bool good = Each(text, ';', [&](std::string_view part) {
        const size_t equals = part.find('=');
        if (part.empty()) {
            return true;
        }
        if (equals == std::string_view::npos) {
            return false;
        }
        const std::string_view name = part.substr(0, equals);
        const std::string_view value = part.substr(equals + 1);
        if (Same(name, "freq")) {
            static constexpr std::string_view NAMES[] = {"daily", "weekly", "monthly", "yearly"};
            for (int i = 0; i < 4; i++) {
                if (Same(value, NAMES[i])) {
                    rule.every = static_cast<CalendarRule::Every>(i);
                    has_every = true;
                }
            }
            return has_every;
        }
        if (Same(name, "interval")) {
            return Parse_Number(value, &rule.interval) && rule.interval > 0;
        }
        if (Same(name, "count")) {
            return Parse_Number(value, &rule.count) && rule.count > 0;
        }
        if (Same(name, "until")) {
            rule.until = value;
            return true;
        }
        if (Same(name, "wkst")) {
            CalendarRule::Weekday start = {};
            const bool known = Parse_Weekday(value, &start) && start.which == 0;
            rule.week_start = start.weekday;
            return known;
        }
        if (Same(name, "bymonth")) {
            return Each(value, ',', [&](std::string_view number) {
                unsigned month = 0;
                const bool known = Parse_Number(number, &month) && month >= 1 && month <= 12;
                rule.months |= known ? static_cast<uint16_t>(1U << month) : 0;
                return known;
            });
        }
        if (Same(name, "bymonthday")) {
            return Parse_List(value, 31, &rule.month_days);
        }
        if (Same(name, "bysetpos")) {
            return Parse_List(value, 366, &rule.positions);
        }
        if (Same(name, "byday")) {
            return Each(value, ',', [&](std::string_view day) {
                CalendarRule::Weekday weekday = {};
                if (!Parse_Weekday(day, &weekday) || rule.weekdays.size() > 400) {
                    return false;
                }
                rule.weekdays.push_back(weekday);
                return true;
            });
        }
        return name.size() > 2 && Same(name.substr(0, 2), "x-");
    });
    return good && has_every ? std::optional<CalendarRule>(std::move(rule)) : std::nullopt;
}

static bool Has_Month(const CalendarRule& rule, const year_month_day& date) {
    return rule.months == 0 || (rule.months >> static_cast<unsigned>(date.month()) & 1) != 0;
}

static bool Has_Month_Day(const CalendarRule& rule, const year_month_day& date) {
    const int day = static_cast<int>(static_cast<unsigned>(date.day()));
    const int length =
        static_cast<int>(static_cast<unsigned>((date.year() / date.month() / std::chrono::last).day()));
    return rule.month_days.empty() ||
           std::any_of(rule.month_days.begin(), rule.month_days.end(),
                       [&](int wanted) { return wanted > 0 ? wanted == day : length + 1 + wanted == day; });
}

// `from` and `to` are the month or year in which the weekdays are counted
static bool Has_Weekday(const CalendarRule& rule, sys_days day, sys_days from, sys_days to) {
    const unsigned weekday = std::chrono::weekday(day).c_encoding();
    return rule.weekdays.empty() ||
           std::any_of(rule.weekdays.begin(), rule.weekdays.end(), [&](const CalendarRule::Weekday& wanted) {
               return wanted.weekday == weekday &&
                      (wanted.which == 0 || wanted.which == (day - from).count() / 7 + 1 ||
                       wanted.which == -((to - day).count() / 7 + 1));
           });
}

// All days of a month that the rule has. `counted_from` and `to` as above
static void Days_Of_Month(const CalendarRule& rule, year_month_day month, sys_days from, sys_days to, unsigned start_day,
                          PsramVector<sys_days>* found) {
    if (!Has_Month(rule, month)) {
        return;
    }
    if (rule.weekdays.empty() && rule.month_days.empty()) {
        const year_month_day date = month.year() / month.month() / std::chrono::day(start_day);
        if (date.ok()) {  // There is no 31 April, and then it does not happen
            found->push_back(sys_days(date));
        }
        return;
    }
    const sys_days last(month.year() / month.month() / std::chrono::last);
    for (sys_days day = sys_days(month.year() / month.month() / 1); day <= last; day += days(1)) {
        if (Has_Month_Day(rule, day) && Has_Weekday(rule, day, from, to)) {
            found->push_back(day);
        }
    }
}

// The days of one period: `number` is how many days, weeks, months or years after the one in which it starts. Returns the
// first day of the period, whether the rule has it or not
static sys_days Days_Of_Period(const CalendarRule& rule, sys_days start, int64_t number, PsramVector<sys_days>* found) {
    found->clear();
    const year_month_day date(start);
    const auto start_day = static_cast<unsigned>(date.day());
    sys_days period = start;
    switch (rule.every) {
        case CalendarRule::DAY:
            period = start + days(number);
            if (Has_Month(rule, period) && Has_Month_Day(rule, period) &&
                (rule.weekdays.empty() || Has_Weekday(rule, period, period, period))) {
                found->push_back(period);
            }
            break;
        case CalendarRule::WEEK: {
            const unsigned weekday = std::chrono::weekday(start).c_encoding();
            period = start - days((weekday + 7 - rule.week_start) % 7) + days(7 * number);
            for (int i = 0; i < 7; i++) {
                const sys_days day = period + days(i);
                const unsigned this_one = std::chrono::weekday(day).c_encoding();
                const bool wanted = rule.weekdays.empty()
                                        ? this_one == weekday
                                        : std::any_of(rule.weekdays.begin(), rule.weekdays.end(),
                                                      [&](const auto& other) { return other.weekday == this_one; });
                if (wanted && Has_Month(rule, day)) {
                    found->push_back(day);
                }
            }
            break;
        }
        case CalendarRule::MONTH: {
            const year_month_day month =
                year_month_day(date.year(), date.month(), std::chrono::day(1)) + std::chrono::months(number);
            period = sys_days(month);
            const sys_days last(month.year() / month.month() / std::chrono::last);
            Days_Of_Month(rule, month, period, last, start_day, found);
            break;
        }
        case CalendarRule::YEAR: {
            const std::chrono::year year = date.year() + std::chrono::years(number);
            period = sys_days(year / 1 / 1);
            const sys_days last(year / 12 / 31);
            // Without a month, weekdays are counted in the whole year, and days of the month are for every one
            const bool every_month = rule.months != 0 || !rule.month_days.empty() || !rule.weekdays.empty();
            for (unsigned i = 1; i <= 12; i++) {
                const year_month_day month = year / std::chrono::month(i) / 1;
                if (!every_month && month.month() != date.month()) {
                    continue;
                }
                const bool whole_year = rule.months == 0 && rule.month_days.empty();
                Days_Of_Month(rule, month, whole_year ? period : sys_days(month),
                              whole_year ? last : sys_days(year / std::chrono::month(i) / std::chrono::last), start_day,
                              found);
            }
            break;
        }
    }
    if (!rule.positions.empty()) {
        const PsramVector<sys_days> all(*found);
        const int count = static_cast<int>(all.size());
        found->clear();
        for (int i = 0; i < count; i++) {
            if (std::any_of(rule.positions.begin(), rule.positions.end(),
                            [&](int wanted) { return wanted == i + 1 || wanted == i - count; })) {
                found->push_back(all[i]);
            }
        }
    }
    return period;
}

// ---- The zones of the file ----

CalendarReader::ZoneRef CalendarReader::Zone_Of(std::string_view name) {
    if (name.empty()) {
        return {};
    }
    // The firmware knows the changes of all years, and some files only the present ones
    ZoneRef zone{std::string(name.substr(0, 64)), -1};
    if (zones.Knows(zone.name)) {
        return zone;
    }
    for (size_t i = 0; i < own_zones.size(); i++) {
        if (std::string_view(own_zones[i].name) == name) {
            zone.own = static_cast<int>(i);
            return zone;
        }
    }
    // Such as /example.org/2019/America/New_York
    for (size_t slash = name.find('/'); slash != std::string_view::npos; slash = name.find('/', slash + 1)) {
        zone.name = std::string(name.substr(slash + 1).substr(0, 64));
        if (zones.Knows(zone.name)) {
            return zone;
        }
    }
    return {};
}

int32_t CalendarReader::Own_Ahead(const OwnZone& zone, int64_t utc) {
    int64_t newest = INT64_MIN;
    int64_t oldest = INT64_MAX;
    int32_t ahead = 0;
    PsramVector<sys_days> in_year;
    for (const Observance& observance : zone.observances) {
        const auto consider = [&](int64_t wall) {
            const int64_t at = wall - observance.from;
            if (at <= utc && at > newest) {
                newest = at;
                ahead = observance.to;
            }
        };
        if (newest == INT64_MIN && observance.start < oldest) {
            oldest = observance.start;
            ahead = observance.from;  // Before the first change
        }
        consider(observance.start);
        for (const int64_t date : observance.dates) {
            consider(date);
        }
        if (!observance.rule || observance.rule->every != CalendarRule::YEAR) {
            continue;
        }
        const sys_days start = Day_Of(observance.start);
        const int year = static_cast<int>(year_month_day(Day_Of(utc + observance.from)).year());
        const int since = year - static_cast<int>(year_month_day(start).year());
        int64_t until = 0;
        bool date_only = false, in_utc = false;
        const bool ends = Parse_Wall(observance.rule->until, &until, &date_only, &in_utc);
        for (int number = std::max(since - 1, 0); number <= since; number++) {
            if (number % observance.rule->interval != 0) {
                continue;
            }
            Days_Of_Period(*observance.rule, start, number, &in_year);
            for (const sys_days day : in_year) {
                const int64_t wall = Seconds(day) + observance.start - Seconds(start);
                if (wall > observance.start && (!ends || wall - (in_utc ? observance.from : 0) <= until)) {
                    consider(wall);
                }
            }
        }
    }
    return ahead;
}

int32_t CalendarReader::Ahead(const ZoneRef& zone, int64_t utc) {
    return zone.own >= 0 ? Own_Ahead(own_zones[zone.own], utc) : zones.SecondsAhead(zone.name, static_cast<time_t>(utc));
}

std::optional<CalendarReader::Moment> CalendarReader::Parse_Moment(std::string_view text, std::string_view zone) {
    Moment moment;
    if (!Parse_Wall(text, &moment.wall, &moment.date_only, &moment.utc)) {
        return std::nullopt;
    }
    if (!moment.date_only && !moment.utc) {
        moment.zone = Zone_Of(zone);
    }
    return moment;
}

int64_t CalendarReader::Key(const Moment& moment) {
    if (moment.date_only || moment.utc) {
        return moment.wall;
    }
    return LocalTime_ToUtc(moment.wall, [&](time_t utc) { return Ahead(moment.zone, utc); }, std::nullopt);
}

// ---- Events ----

void CalendarReader::Add(int64_t start, int64_t duration, bool all_day, bool repeats) {
    const int64_t margin = all_day ? DAY : 0;
    if (start - margin > last || (start + duration + margin <= first && start < first)) {
        return;
    }
    if (std::find(draft.except.begin(), draft.except.end(), start) != draft.except.end()) {
        return;
    }
    Found one = {};
    one.event.start = start;
    one.event.end = start + duration;
    one.event.all_day = all_day;
    one.uid = draft.uid;
    one.original = start;
    one.repeats = repeats;
    if (repeats && std::any_of(found.begin(), found.end(), [&](const Found& other) {
            return other.repeats && other.uid == one.uid && other.original == start;
        })) {
        return;  // Also listed as one more date
    }
    size_t place = found.size();
    if (place < CALENDAR_MOST_EVENTS) {
        found.push_back(one);
    } else {
        // Only the soonest are kept
        const auto latest = std::max_element(found.begin(), found.end(), [](const Found& a, const Found& b) {
            return a.event.start < b.event.start;
        });
        if (latest->event.start <= start) {
            return;
        }
        place = latest - found.begin();
        found[place] = one;
    }
    Clean_Name(draft.name, found[place].event.name);
}

void CalendarReader::Repeat(const CalendarRule& rule, const Moment& start, int64_t duration) {
    const sys_days first_day = Day_Of(start.wall);
    const int64_t time_of_day = start.wall - Seconds(first_day);
    int64_t until = INT64_MAX;
    if (!rule.until.empty()) {
        bool date_only = false, utc = false;
        if (!Parse_Wall(rule.until, &until, &date_only, &utc)) {
            not_supported++;
            return Add(Key(start), duration, start.date_only, true);
        }
        if (date_only) {
            until += DAY - 1;
        } else if (utc && !start.date_only && !start.utc) {
            until += Ahead(start.zone, until);
        }
    }
    const int64_t from = first - MARGIN - duration;
    const int64_t to = std::min(last + MARGIN, until);
    if (start.wall > to || until < from) {
        return;
    }
    const bool same_clock = draft.end && !start.date_only && !draft.end->date_only && !start.utc && !draft.end->utc &&
                            start.zone.own == draft.end->zone.own && start.zone.name == draft.end->zone.name;
    Moment moment = start;
    const auto add = [&](sys_days day) {
        moment.wall = Seconds(day) + time_of_day;
        if (moment.wall < from) {
            return;
        }
        const int64_t starts = Key(moment);
        int64_t length = duration;
        if (same_clock) {
            // One from 23:00 to 7:00 ends at 7:00 every time, also in the night when the clock changes
            Moment end = moment;
            end.wall += draft.end->wall - start.wall;
            length = std::max<int64_t>(Key(end) - starts, 0);
        }
        Add(starts, length, moment.date_only, true);
    };
    add(first_day);  // Always the first time, whether the rule has it or not
    uint32_t times = 1;

    // Without a limit to the number of times, what is long past is skipped
    int64_t number = 0;
    if (rule.count == 0 && start.wall < from) {
        static constexpr int64_t LONGEST[] = {1, 7, 31, 366};  // In days
        number = (from - start.wall) / DAY / LONGEST[rule.every] / rule.interval * rule.interval;
        number = std::max<int64_t>(number - rule.interval, 0);
    }
    PsramVector<sys_days> in_period;
    for (;; number += rule.interval) {
        if (++work > MOST_WORK || (rule.every == CalendarRule::YEAR && number > LAST_YEAR)) {
            return;
        }
        const sys_days period = Days_Of_Period(rule, first_day, number, &in_period);
        if (Seconds(period) > to) {
            return;
        }
        for (const sys_days day : in_period) {
            if (day <= first_day) {
                continue;
            }
            if (Seconds(day) + time_of_day > to || (rule.count > 0 && ++times > rule.count)) {
                return;
            }
            add(day);
        }
    }
}

void CalendarReader::Event_Done() {
    if (!draft.start) {
        return;
    }
    if (draft.original && *draft.original > first - LONGEST_PAST && *draft.original < last + MARGIN &&
        changes.size() < MOST_CHANGES) {
        changes.push_back({draft.uid, *draft.original});
    }
    if (draft.cancelled) {
        return;
    }
    const Moment& start = *draft.start;
    const bool repeats = !draft.original && (!draft.rule.empty() || !draft.also.empty());
    // Most events are long past, and need no exact time
    const int64_t about_end = draft.end ? draft.end->wall : start.wall + draft.duration.value_or(DAY);
    if (start.wall > last + MARGIN || (!repeats && about_end < first - MARGIN)) {
        return;
    }
    int64_t duration = 0;
    if (start.date_only) {
        duration = draft.end ? Seconds(Day_Of(draft.end->wall)) - start.wall : draft.duration.value_or(DAY);
        duration = std::max<int64_t>(duration / DAY, 1) * DAY;
    } else if (draft.end) {
        duration = std::max<int64_t>(Key(*draft.end) - Key(start), 0);
    } else {
        duration = draft.duration.value_or(0);
    }
    if (draft.original || draft.rule.empty()) {
        Add(Key(start), duration, start.date_only, repeats);
    } else if (const std::optional<CalendarRule> rule = Calendar_ParseRule(draft.rule)) {
        Repeat(*rule, start, duration);
    } else {
        not_supported++;
        Add(Key(start), duration, start.date_only, true);
    }
    if (repeats) {
        for (const int64_t date : draft.also) {
            Add(date, duration, start.date_only, true);
        }
    }
}

// The dates of a line that are near the time that matters
void CalendarReader::Keep_Dates(const Property& property, PsramVector<int64_t>* dates) {
    Each(property.value, ',', [&](std::string_view text) {
        const std::optional<Moment> moment = Parse_Moment(text.substr(0, text.find('/')), property.zone);
        if (moment && moment->wall > first - LONGEST_PAST && moment->wall < last + MARGIN && dates->size() < MOST_DATES) {
            dates->push_back(Key(*moment));
        }
        return true;
    });
}

void CalendarReader::Event_Property(const Property& property) {
    if (Same(property.name, "dtstart")) {
        draft.start = Parse_Moment(property.value, property.zone);
    } else if (Same(property.name, "dtend")) {
        draft.end = Parse_Moment(property.value, property.zone);
    } else if (Same(property.name, "duration")) {
        draft.duration = Parse_Duration(property.value);
    } else if (Same(property.name, "rrule")) {
        draft.rule = property.value;
    } else if (Same(property.name, "rdate")) {
        Keep_Dates(property, &draft.also);
    } else if (Same(property.name, "exdate")) {
        Keep_Dates(property, &draft.except);
    } else if (Same(property.name, "recurrence-id")) {
        const std::optional<Moment> moment = Parse_Moment(property.value, property.zone);
        draft.original = moment ? Key(*moment) : INT64_MIN;
    } else if (Same(property.name, "summary")) {
        draft.name = property.value.substr(0, 1024);
    } else if (Same(property.name, "status")) {
        draft.cancelled = Same(property.value, "cancelled");
    } else if (Same(property.name, "uid")) {
        draft.uid = Hash(property.value);
    }
}

void CalendarReader::Observance_Property(const Property& property) {
    Observance& observance = own_zones.back().observances.back();
    bool date_only = false, utc = false;
    if (Same(property.name, "dtstart")) {
        Parse_Wall(property.value, &observance.start, &date_only, &utc);
    } else if (Same(property.name, "tzoffsetfrom")) {
        Parse_Offset(property.value, &observance.from);
    } else if (Same(property.name, "tzoffsetto")) {
        Parse_Offset(property.value, &observance.to);
    } else if (Same(property.name, "rrule")) {
        observance.rule = Calendar_ParseRule(property.value);
    } else if (Same(property.name, "rdate")) {
        Each(property.value, ',', [&](std::string_view text) {
            int64_t wall = 0;
            if (Parse_Wall(text, &wall, &date_only, &utc) && zone_date_count < MOST_ZONE_DATES) {
                zone_date_count++;
                observance.dates.push_back(wall);
            }
            return true;
        });
    }
}

// ---- Lines ----

void CalendarReader::Begin(std::string_view what) {
    const Part inside = depth > 0 && depth <= 8 ? parts[depth - 1] : OTHER;
    Part part = OTHER;
    if (depth == 0 && Same(what, "vcalendar")) {
        part = CALENDAR;
    } else if (inside == CALENDAR && Same(what, "vevent")) {
        part = EVENT;
        draft = {};
    } else if (inside == CALENDAR && Same(what, "vtimezone") && own_zones.size() < MOST_ZONES) {
        part = ZONE;
        own_zones.emplace_back();
    } else if (inside == ZONE && (Same(what, "standard") || Same(what, "daylight")) &&
               observance_count < MOST_OBSERVANCES) {
        observance_count++;
        part = OBSERVANCE;
        own_zones.back().observances.emplace_back();
    }
    if (depth < 8) {
        parts[depth] = part;
    }
    depth++;
}

void CalendarReader::End() {
    if (depth == 0) {
        return;
    }
    depth--;
    const Part part = depth < 8 ? parts[depth] : OTHER;
    if (part == EVENT) {
        Event_Done();
    } else if (part == CALENDAR) {
        complete = true;
    }
}

void CalendarReader::Read(const Property& property) {
    if (Same(property.name, "begin")) {
        Begin(property.value);
    } else if (Same(property.name, "end")) {
        End();
    } else if (depth > 0 && depth <= 8) {
        const Part part = parts[depth - 1];
        if (part == EVENT) {
            Event_Property(property);
        } else if (part == OBSERVANCE) {
            Observance_Property(property);
        } else if (part == ZONE && Same(property.name, "tzid")) {
            own_zones.back().name = property.value.substr(0, LONGEST_ZONE_NAME);
        }
    }
}

// One whole line: its name, a ; before each parameter, a : and the value. A parameter in quotes can have both signs
void CalendarReader::Line() {
    std::string_view text = line;
    if (!started) {
        if (text.starts_with("\xEF\xBB\xBF")) {
            text.remove_prefix(3);
        }
        if (text.empty()) {
            return;
        }
        started = true;
        wrong = !Same(text.substr(0, text.find_last_not_of(" \t") + 1), "begin:vcalendar");
        if (wrong) {
            return;
        }
        text = "BEGIN:VCALENDAR";
    }
    Property property;
    size_t from = 0;
    bool quoted = false;
    for (size_t i = 0; i < text.size(); i++) {
        const char c = text[i];
        if (c == '"') {
            quoted = !quoted;
        } else if (!quoted && (c == ';' || c == ':')) {
            const std::string_view part = text.substr(from, i - from);
            if (from == 0) {
                property.name = part;
            } else if (part.size() > 5 && Same(part.substr(0, 5), "tzid=")) {
                property.zone = part.substr(5);
                if (property.zone.size() > 1 && property.zone.front() == '"' && property.zone.back() == '"') {
                    property.zone = property.zone.substr(1, property.zone.size() - 2);
                }
            }
            from = i + 1;
            if (c == ':') {
                property.value = text.substr(from);
                Read(property);
                return;
            }
        }
    }
}

// ----

CalendarReader::CalendarReader(time_t now, CalendarZones& zones)
    : first(now), last(now + CALENDAR_DAYS * DAY), zones(zones) {}

bool CalendarReader::Take(std::string_view piece) {
    while (!piece.empty() && !wrong) {
        if (line_ended) {
            line_ended = false;
            if (piece[0] == ' ' || piece[0] == '\t') {
                piece.remove_prefix(1);
                continue;
            }
            Line();
            line.clear();
            continue;
        }
        const size_t end = piece.find('\n');
        const std::string_view part = piece.substr(0, end);
        line.append(part.substr(0, LONGEST_LINE - std::min(line.size(), LONGEST_LINE)));
        if (!started && line.size() > 256) {
            wrong = true;  // Such as a web page
        }
        if (end == std::string_view::npos) {
            break;
        }
        piece.remove_prefix(end + 1);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        line_ended = true;
    }
    return !wrong;
}

bool CalendarReader::Finish(PsramVector<CalendarEvent>* events) {
    if (!wrong && !line.empty()) {
        if (line.back() == '\r') {
            line.pop_back();
        }
        Line();
    }
    if (wrong || !complete || depth != 0) {
        return false;
    }
    events->clear();
    for (const Found& one : found) {
        const bool changed = one.repeats && std::any_of(changes.begin(), changes.end(), [&](const Change& change) {
                                 return change.uid == one.uid && change.original == one.original;
                             });
        if (!changed) {
            events->push_back(one.event);
        }
    }
    std::sort(events->begin(), events->end(),
              [](const CalendarEvent& a, const CalendarEvent& b) { return a.start < b.start; });
    return true;
}
