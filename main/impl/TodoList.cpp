#include "TodoList.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <string_view>

using std::chrono::seconds;

static constexpr std::string_view HEADER = "todo 1";

// Without control characters, which would break the saved lines, and without spaces at the ends. Cut to LONGEST_TODO
// bytes, at the end of a UTF-8 character
static std::string Clean(std::string_view text) {
    std::string clean;
    for (const char c : text) {
        if ((unsigned char)c >= ' ' && c != 0x7F) {
            clean += c;
        }
    }
    clean.erase(0, clean.find_first_not_of(' '));
    if (clean.size() > LONGEST_TODO) {
        size_t end = LONGEST_TODO;
        while (end > 0 && ((unsigned char)clean[end] & 0xC0) == 0x80) {
            end--;
        }
        clean.resize(end);
    }
    clean.erase(clean.find_last_not_of(' ') + 1);
    return clean;
}

std::vector<Todo>::iterator TodoList::Find(uint32_t id) {
    return std::find_if(items.begin(), items.end(), [id](const Todo& item) { return item.id == id; });
}

bool TodoList::AllTicked() const {
    return !items.empty() && std::all_of(items.begin(), items.end(), [](const Todo& item) { return item.ticked; });
}

bool TodoList::Is_Finished(Day finished_day) const {
    return std::binary_search(finished.begin(), finished.end(), finished_day);
}

void TodoList::Record(Day day_finished) {
    const auto place = std::lower_bound(finished.begin(), finished.end(), day_finished);
    if (place != finished.end() && *place == day_finished) {
        return;
    }
    finished.insert(place, day_finished);
    if (finished.size() > MOST_FINISHED_DAYS) {
        finished.erase(finished.begin());
    }
}

void TodoList::Forget(Day day_not_finished) {
    std::erase(finished, day_not_finished);
}

void TodoList::Finish_If_All_Ticked() {
    if (!AllTicked()) {
        return;
    }
    if (today) {
        Record(*today);
    } else {
        finished_unknown = true;
    }
}

bool TodoList::Add(const std::string& text) {
    const std::string clean = Clean(text);
    if (clean.empty() || items.size() >= MOST_TODOS) {
        return false;
    }
    items.push_back({++last_id, clean, false});
    return true;
}

bool TodoList::Edit(uint32_t id, const std::string& text) {
    const std::string clean = Clean(text);
    if (clean.empty()) {
        return Remove(id);
    }
    const auto item = Find(id);
    if (item == items.end() || item->text == clean) {
        return false;
    }
    item->text = clean;
    return true;
}

bool TodoList::Remove(uint32_t id) {
    const auto item = Find(id);
    if (item == items.end()) {
        return false;
    }
    const bool was_ticked = item->ticked;
    items.erase(item);
    std::erase_if(unknown, [id](const Unknown& tick) { return tick.id == id; });
    std::erase(extra, id);
    if (!was_ticked) {
        Finish_If_All_Ticked();  // It may have been the last one that was left to do
    }
    return true;
}

bool TodoList::SetTicked(uint32_t id, bool ticked, seconds up) {
    const auto item = Find(id);
    if (item == items.end() || item->ticked == ticked) {
        return false;
    }
    const bool was_all_ticked = AllTicked();
    const bool was_finished = finished_unknown || (day && Is_Finished(*day));
    item->ticked = ticked;
    std::erase_if(unknown, [id](const Unknown& tick) { return tick.id == id; });
    const bool was_extra = std::erase(extra, id) > 0;
    if (ticked) {
        if (was_finished) {
            extra.push_back(id);
        }
        if (!today) {
            unknown.push_back({id, up});
        }
        Finish_If_All_Ticked();
    } else if (was_all_ticked && !was_extra) {
        finished_unknown = false;
        if (today) {
            Forget(*today);
        }
    }
    return true;
}

bool TodoList::SetToday(Day new_today, seconds since_midnight, seconds up, bool* ticks_cleared) {
    if (ticks_cleared) {
        *ticks_cleared = false;
    }
    if (today == new_today) {
        return false;
    }
    today = new_today;
    bool changed = day != new_today;
    if (day && new_today > *day) {
        for (Todo& item : items) {
            const bool made_today = std::any_of(unknown.begin(), unknown.end(), [&](const Unknown& tick) {
                return tick.id == item.id && up - tick.up <= since_midnight;
            });
            if (item.ticked && !made_today) {
                item.ticked = false;
                if (ticks_cleared) {
                    *ticks_cleared = true;
                }
            }
        }
    }
    if (day && changed) {
        extra.clear();
        // Arriving on a day that is finished already, the ticks that stayed are not the ones that finished it
        for (const Todo& item : items) {
            if (item.ticked && Is_Finished(new_today)) {
                extra.push_back(item.id);
            }
        }
    }
    day = new_today;
    if (finished_unknown && AllTicked()) {
        const size_t before = finished.size();
        Record(new_today);
        changed = changed || finished.size() != before;
    }
    finished_unknown = false;
    unknown.clear();
    return changed;
}

// ---- Saving ----
// One thing on a line: the header, the day of the ticks, the items and the finished days.
//     todo 1
//     day 2026-12-26
//     item 1 Make bed        (1 is ticked, 2 is ticked when the day was finished already)
//     done 2026-12-25

static std::string Format_Day(TodoList::Day day) {
    const std::chrono::year_month_day date(day);
    char text[16];
    snprintf(text, sizeof(text), "%04d-%02u-%02u", (int)date.year(), (unsigned)date.month(), (unsigned)date.day());
    return text;
}

static bool Parse_Number(std::string_view text, int* number) {
    const auto result = std::from_chars(text.data(), text.data() + text.size(), *number);
    return result.ec == std::errc() && result.ptr == text.data() + text.size();
}

static std::optional<TodoList::Day> Parse_Day(std::string_view text) {
    int year = 0;
    int month = 0;
    int day = 0;
    if (text.size() != 10 || text[4] != '-' || text[7] != '-' || !Parse_Number(text.substr(0, 4), &year) ||
        !Parse_Number(text.substr(5, 2), &month) || !Parse_Number(text.substr(8, 2), &day)) {
        return std::nullopt;
    }
    const std::chrono::year_month_day date(std::chrono::year(year), std::chrono::month((unsigned)month),
                                           std::chrono::day((unsigned)day));
    if (!date.ok()) {
        return std::nullopt;
    }
    return TodoList::Day(date);
}

std::string TodoList::Format() const {
    std::string contents(HEADER);
    contents += '\n';
    if (day) {
        contents += "day " + Format_Day(*day) + '\n';
    }
    for (const Todo& item : items) {
        const bool is_extra = std::find(extra.begin(), extra.end(), item.id) != extra.end();
        contents += !item.ticked ? "item 0 " : is_extra ? "item 2 " : "item 1 ";
        contents += item.text;
        contents += '\n';
    }
    for (const Day finished_day : finished) {
        contents += "done " + Format_Day(finished_day) + '\n';
    }
    return contents;
}

bool TodoList::Parse(const std::string& contents) {
    TodoList parsed;
    bool header = false;
    for (size_t start = 0; start < contents.size();) {
        size_t end = contents.find('\n', start);
        if (end == std::string::npos) {
            end = contents.size();
        }
        const std::string_view line = std::string_view(contents).substr(start, end - start);
        start = end + 1;
        if (!header) {
            if (line != HEADER) {
                return false;
            }
            header = true;
        } else if (line.starts_with("day ")) {
            parsed.day = Parse_Day(line.substr(4));
        } else if (line.starts_with("item 0 ") || line.starts_with("item 1 ") || line.starts_with("item 2 ")) {
            const char state = line[5];
            if (parsed.Add(std::string(line.substr(7)))) {
                parsed.items.back().ticked = state != '0';
                if (state == '2') {
                    parsed.extra.push_back(parsed.items.back().id);
                }
            }
        } else if (line.starts_with("done ")) {
            if (const std::optional<Day> finished_day = Parse_Day(line.substr(5))) {
                parsed.Record(*finished_day);
            }
        }
    }
    if (!header) {
        return false;
    }
    *this = std::move(parsed);
    return true;
}
