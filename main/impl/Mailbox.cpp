#include "Mailbox.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <string_view>

#include "../ui/ui_message_texts.h"
#include "TodoStreak.h"

using std::chrono::days;
using std::chrono::floor;
using std::chrono::minutes;

static constexpr std::string_view HEADER = "mailbox 1";
static constexpr int THURSDAY_MINUTE = 16 * 60;
static constexpr int MINUTES_IN_A_DAY = 24 * 60;

// It came for that day already. Also if it came for the day after, which happens when the clock goes back past midnight
static bool Came(const std::optional<Mailbox::Day>& last_day, Mailbox::Day day) {
    return last_day && *last_day >= day && *last_day - day <= days(1);
}

int Mailbox::Unread() const {
    return (int)std::count_if(mails.begin(), mails.end(), [](const Mail& mail) { return mail.unread; });
}

bool Mailbox::MarkRead() {
    const bool changed = Unread() > 0;
    for (Mail& mail : mails) {
        mail.unread = false;
    }
    return changed;
}

void Mailbox::Add(MailKind kind, bool turned_on, int minute) {
    if (!turned_on) {
        return;
    }
    mails.push_back({++last_id, kind, minute, true});
    if (mails.size() > MOST_MAILS) {
        mails.erase(mails.begin());
    }
}

bool Mailbox::Passed(LocalTime now, int minute, Day* day) const {
    if (!last) {
        return false;
    }
    // Yesterday's too, for a time just before midnight
    const Day today = floor<days>(now);
    for (const Day candidate : {today - days(1), today}) {
        const LocalTime time = candidate + minutes(minute);
        if (*last < time && time <= now && now - time <= MOST_LATE) {
            *day = candidate;
            return true;
        }
    }
    return false;
}

void Mailbox::Check_Todo(Day today, const std::vector<Day>& finished, bool turned_on) {
    if (Came(todo_day, today) || !std::binary_search(finished.begin(), finished.end(), today)) {
        return;
    }
    todo_day = today;

    // The next 7 days count from the last ones that were praised
    int streak = TodoStreak_Until(finished, today);
    if (seven_day && *seven_day <= today) {
        streak = std::min(streak, (int)(today - *seven_day).count());
    }
    if (streak < TODO_STREAK_GOAL) {
        Add(MailKind::TODO_DONE, turned_on);
        return;
    }
    Add(seven_day ? MailKind::SEVEN_AGAIN : MailKind::COLOURS, turned_on);
    seven_day = today;
}

bool Mailbox::Update(std::optional<LocalTime> now, const std::vector<Day>& finished, bool turned_on, int bedtime) {
    bool changed = false;
    if (!unlocked && TodoStreak_Longest(finished) >= TODO_STREAK_GOAL) {
        unlocked = changed = true;
    }
    if (!now) {
        return changed;
    }

    const std::optional<Day> todo_before = todo_day;
    Check_Todo(floor<days>(*now), finished, turned_on);
    changed = changed || todo_day != todo_before;

    Day day = {};
    if (Passed(*now, THURSDAY_MINUTE, &day) && std::chrono::weekday(day) == std::chrono::Thursday &&
        !Came(thursday_day, day)) {
        thursday_day = day;
        Add(MailKind::THURSDAY, turned_on);
        changed = true;
    }
    if (Passed(*now, bedtime, &day) && !Came(bedtime_day, day)) {
        bedtime_day = day;
        Add(MailKind::BEDTIME, turned_on, bedtime);
        changed = true;
    }
    last = now;
    return changed;
}

std::string Mailbox_Text(const Mail& mail, bool hour_24) {
    switch (mail.kind) {
        case MailKind::COLOURS:
            return COLOURS_EARNED ? UI_MESSAGE_COLOURS : UI_MESSAGE_SEVEN;
        case MailKind::SEVEN_AGAIN:
            return UI_MESSAGE_SEVEN_AGAIN;
        case MailKind::THURSDAY:
            return UI_MESSAGE_THURSDAY;
        case MailKind::BEDTIME: {
            const int hour = mail.minute / 60;
            char time[16];
            char text[160];
            snprintf(time, sizeof(time), "%d:%02d", hour_24 ? hour : (hour + 11) % 12 + 1, mail.minute % 60);
            snprintf(text, sizeof(text), UI_MESSAGE_BEDTIME, time);
            return text;
        }
        default:
            return UI_MESSAGE_TODO_DONE;
    }
}

// ---- Saving ----
// One thing on a line: the header, "unlocked" once the colours are, the last day that each message came for, in days
// since 1970, and the messages, oldest first.
//     mailbox 1
//     unlocked
//     day todo 20813
//     day seven 20813
//     mail read bedtime 1230
//     mail new colours

struct KindName {
    MailKind kind;
    std::string_view name;
};
static constexpr KindName KINDS[] = {
    {MailKind::TODO_DONE, "todo"},   {MailKind::COLOURS, "colours"},   {MailKind::SEVEN_AGAIN, "seven"},
    {MailKind::BEDTIME, "bedtime"},  {MailKind::THURSDAY, "thursday"},
};

static bool Parse_Number(std::string_view text, int* number) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), *number);
    return result.ec == std::errc() && result.ptr == text.data() + text.size();
}

// Takes the first word off the line
static std::string_view Next_Word(std::string_view* line) {
    const size_t end = std::min(line->find(' '), line->size());
    const std::string_view word = line->substr(0, end);
    line->remove_prefix(std::min(end + 1, line->size()));
    return word;
}

std::string Mailbox::Format() const {
    std::string contents(HEADER);
    contents += '\n';
    if (unlocked) {
        contents += "unlocked\n";
    }
    const auto add_day = [&contents](const char* name, const std::optional<Day>& day) {
        if (day) {
            contents += "day " + std::string(name) + ' ' + std::to_string(day->time_since_epoch().count()) + '\n';
        }
    };
    add_day("todo", todo_day);
    add_day("seven", seven_day);
    add_day("bedtime", bedtime_day);
    add_day("thursday", thursday_day);
    for (const Mail& mail : mails) {
        contents += mail.unread ? "mail new " : "mail read ";
        contents += std::find_if(std::begin(KINDS), std::end(KINDS),
                                 [&mail](const KindName& kind) { return kind.kind == mail.kind; })->name;
        if (mail.kind == MailKind::BEDTIME) {
            contents += ' ' + std::to_string(mail.minute);
        }
        contents += '\n';
    }
    return contents;
}

bool Mailbox::Parse(const std::string& contents) {
    Mailbox parsed;
    std::string_view rest = contents;
    bool header = false;
    while (!rest.empty()) {
        const size_t end = std::min(rest.find('\n'), rest.size());
        std::string_view line = rest.substr(0, end);
        rest.remove_prefix(std::min(end + 1, rest.size()));
        if (!header) {
            if (line != HEADER) {
                return false;
            }
            header = true;
            continue;
        }
        const std::string_view type = Next_Word(&line);
        if (type == "unlocked") {
            parsed.unlocked = true;
        } else if (type == "day") {
            const std::string_view name = Next_Word(&line);
            std::optional<Day>* const day = name == "todo"       ? &parsed.todo_day
                                            : name == "seven"    ? &parsed.seven_day
                                            : name == "bedtime"  ? &parsed.bedtime_day
                                            : name == "thursday" ? &parsed.thursday_day
                                                                 : nullptr;
            int number = 0;
            if (day && Parse_Number(line, &number)) {
                *day = Day(days(number));
            }
        } else if (type == "mail") {
            const bool unread = Next_Word(&line) == "new";
            const std::string_view name = Next_Word(&line);
            const KindName* const kind = std::find_if(std::begin(KINDS), std::end(KINDS),
                                                      [name](const KindName& known) { return known.name == name; });
            int minute = 0;
            if (kind == std::end(KINDS) ||
                (kind->kind == MailKind::BEDTIME &&
                 (!Parse_Number(line, &minute) || minute < 0 || minute >= MINUTES_IN_A_DAY))) {
                continue;
            }
            parsed.Add(kind->kind, true, minute);
            parsed.mails.back().unread = unread;
        }
    }
    if (!header) {
        return false;
    }
    *this = std::move(parsed);
    return true;
}
