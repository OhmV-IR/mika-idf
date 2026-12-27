/**
 * The to-do list: a daily checklist. Ticks clear at local midnight, or at the next start if the device was off then, and
 * the items stay. Nothing clears while the time is unknown. TodoList.h has the exact rules.
 *
 * The list survives restarts and `idf.py flash`, see Storage.h. EVENT_TODO tells that it changed, and then Todo_Get has
 * the new one.
 *
 * All functions are quick and safe from any task, but not from an interrupt or the constructor of a global variable.
 * A change works at once, and is saved by the to-do task.
 */
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

constexpr size_t MOST_TODOS = 20;
constexpr size_t LONGEST_TODO = 40;  // Bytes. Longer texts are cut off
constexpr size_t MOST_FINISHED_DAYS = 400;

struct Todo {
    uint32_t id;  // Stays the same while the item exists, until a restart
    std::string text;
    bool ticked;
};

bool Todo_Start();

std::vector<Todo> Todo_Get();

// False, and nothing changes, if the list is full or the text has nothing to show
bool Todo_Add(const std::string& text);
void Todo_Edit(uint32_t id, const std::string& text);  // A text with nothing to show removes the item
void Todo_SetTicked(uint32_t id, bool ticked);

// The days of local time on which the whole list was finished, oldest first, and at most the last MOST_FINISHED_DAYS
std::vector<std::chrono::sys_days> Todo_FinishedDays();
