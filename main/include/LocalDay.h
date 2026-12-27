/**
 * Days of local time: which one it is, and how one is written in a saved file, as 2026-12-26.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <charconv>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <optional>
#include <string>
#include <string_view>

// `local` is what Clock_ToLocal returns, or Event::clock
inline std::chrono::sys_days LocalDay_Of(const struct tm& local) {
    return std::chrono::year_month_day(std::chrono::year(local.tm_year + 1900),
                                       std::chrono::month((unsigned)local.tm_mon + 1),
                                       std::chrono::day((unsigned)local.tm_mday));
}

inline std::string LocalDay_Format(std::chrono::sys_days day) {
    const std::chrono::year_month_day date(day);
    char text[16];
    snprintf(text, sizeof(text), "%04d-%02u-%02u", (int)date.year(), (unsigned)date.month(), (unsigned)date.day());
    return text;
}

// Empty if this is not a day
inline std::optional<std::chrono::sys_days> LocalDay_Parse(std::string_view text) {
    const auto number = [](std::string_view digits, int* value) {
        const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), *value);
        return result.ec == std::errc() && result.ptr == digits.data() + digits.size();
    };
    int year = 0;
    int month = 0;
    int day = 0;
    if (text.size() != 10 || text[4] != '-' || text[7] != '-' || !number(text.substr(0, 4), &year) ||
        !number(text.substr(5, 2), &month) || !number(text.substr(8, 2), &day)) {
        return std::nullopt;
    }
    const std::chrono::year_month_day date(std::chrono::year(year), std::chrono::month((unsigned)month),
                                           std::chrono::day((unsigned)day));
    if (!date.ok()) {
        return std::nullopt;
    }
    return std::chrono::sys_days(date);
}
