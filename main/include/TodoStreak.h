/**
 * How many days in a row the whole to-do list was finished, counted from Todo_FinishedDays. For MailboxService.cpp and
 * its tests only, everything else uses Mailbox_TodoStreak and Mailbox_ColoursUnlocked in MailboxService.h.
 *
 * Uses only standard C++, so tests/ can run it on a PC.
 */
#pragma once
#include <chrono>
#include <vector>

constexpr int TODO_STREAK_GOAL = 7;  // Days in a row that unlock the colours, and that a message praises

// The finished days are in order, oldest first, and each is there once.

// The days in a row up to today. A today that is not finished does not break them, because it still can be
int TodoStreak_Until(const std::vector<std::chrono::sys_days>& finished, std::chrono::sys_days today);

// The most days in a row there have been
int TodoStreak_Longest(const std::vector<std::chrono::sys_days>& finished);
