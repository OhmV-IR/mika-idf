/**
 * The friendly messages that the device leaves on MessagesScreen, such as praise for a finished to-do list or that it is
 * bedtime. They make no sound and do not wake the screen. Not to be confused with Messages.h, which shows an error or a
 * question on top of everything at once.
 *
 * Mailbox.h has the exact rules of when they come, and ui/ui_message_texts.h the wording. SETTING_MESSAGES turns them off,
 * and SETTING_BEDTIME is when it is bedtime. The newest MOST_MAILS are kept, also after a restart and `idf.py flash`.
 *
 * This service also knows how often the to-do list was finished, which unlocks the colours of the device.
 *
 * EVENT_MAILBOX tells that something here changed. All functions are quick and safe from any task, but not from an
 * interrupt or the constructor of a global variable.
 */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

constexpr size_t MOST_MAILS = 10;

struct MailboxItem {
    uint32_t id;  // Stays the same until a restart
    std::string text;
    bool unread;
    bool colours;  // It tells that the colours are unlocked, so it has a button to them
};

bool Mailbox_Start();

std::vector<MailboxItem> Mailbox_Get();  // Newest first
int Mailbox_Unread();
void Mailbox_MarkRead();  // All of them

// How many days in a row the whole to-do list was finished, up to today, or up to yesterday while today's is not finished
// yet. While the time is unknown, up to the last day that it was finished. It can change with EVENT_TODO, which also comes
// when a new day starts.
int Mailbox_TodoStreak();

// If the whole list was ever finished 7 days in a row (TODO_STREAK_GOAL in TodoStreak.h). Stays true for good, also when
// messages are turned off. It changes with EVENT_MAILBOX. False until the service has loaded, shortly after the start.
bool Mailbox_ColoursUnlocked();
