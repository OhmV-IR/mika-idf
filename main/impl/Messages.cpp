#include "Messages.h"

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "Events.h"

using Clock = std::chrono::steady_clock;

static constexpr size_t MOST_MESSAGES = 8;
static constexpr std::chrono::seconds QUIET(2);  // An error that closed shows again after nobody asked for it this long

enum SlotState : uint8_t {
    SLOT_FREE,
    SLOT_WAITING,
    SLOT_SHOWING,
    SLOT_CLOSED,  // An error, remembered to recognise repeats
};

struct Slot {
    SlotState state = SLOT_FREE;
    Clock::time_point asked;  // The last time somebody asked for it
    Message message;
};

// Held while using anything below. Must not be used before setup(), see Events.cpp
static std::mutex s_mutex;
static Slot s_slots[MOST_MESSAGES];
static uint32_t s_last_number;

// Text that does not fit ends in "…". Never cuts a letter of several bytes in half
template <size_t SIZE>
static void Copy(char (&to)[SIZE], const char* from) {
    static const char DOTS[] = "\xE2\x80\xA6";
    size_t length = strlen(from);
    if (length < SIZE) {
        memcpy(to, from, length + 1);
        return;
    }
    length = SIZE - sizeof(DOTS);
    while (length > 0 && (from[length] & 0xC0) == 0x80) {
        length--;
    }
    memcpy(to, from, length);
    memcpy(to + length, DOTS, sizeof(DOTS));
}

static bool Is_Same(const Message& a, const Message& b) {
    return a.question == b.question && strcmp(a.title, b.title) == 0 && strcmp(a.text, b.text) == 0 &&
           strcmp(a.button, b.button) == 0 && strcmp(a.cancel, b.cancel) == 0;
}

// The slot for a new message: a free one, or else the oldest closed one, or else that of the oldest waiting error.
// Null if all others are questions, or showing
static Slot* Find_Room() {
    Slot* closed = nullptr;
    Slot* waiting = nullptr;
    for (Slot& slot : s_slots) {
        if (slot.state == SLOT_FREE) {
            return &slot;
        }
        if (slot.state == SLOT_CLOSED && (closed == nullptr || slot.asked < closed->asked)) {
            closed = &slot;
        }
        if (slot.state == SLOT_WAITING && !slot.message.question &&
            (waiting == nullptr || slot.message.number < waiting->message.number)) {
            waiting = &slot;
        }
    }
    return closed != nullptr ? closed : waiting;
}

enum Request { REQUEST_ADDED, REQUEST_REPEATED, REQUEST_REFUSED };

// Sets the number of the message
static Request Add(Message* message) {
    const Clock::time_point now = Clock::now();
    std::lock_guard<std::mutex> lock(s_mutex);
    for (Slot& slot : s_slots) {
        if (slot.state == SLOT_FREE || !Is_Same(slot.message, *message)) {
            continue;
        }
        if (slot.state == SLOT_CLOSED && now - slot.asked >= QUIET) {
            slot.state = SLOT_FREE;
            continue;
        }
        slot.asked = now;
        message->number = slot.message.number;
        return REQUEST_REPEATED;
    }
    message->number = ++s_last_number;
    Slot* slot = Find_Room();
    if (slot == nullptr) {
        return REQUEST_REFUSED;
    }
    *slot = {SLOT_WAITING, now, *message};
    return REQUEST_ADDED;
}

// Wakes the UI task, which then calls Messages_Next
static void Publish_Waiting() {
    Event event = {EVENT_MESSAGE, {}};
    Events_Publish(event);
}

static void Publish_Answer(uint32_t number, bool confirmed) {
    Event event = {EVENT_ANSWER, {}};
    event.answer = {number, confirmed};
    Events_Publish(event);
}

void Message_Show(const char* title, const char* text, const char* button) {
    Message message = {};
    Copy(message.title, title);
    Copy(message.text, text);
    Copy(message.button, button);
    switch (Add(&message)) {
        case REQUEST_ADDED:
            Publish_Waiting();
            break;
        case REQUEST_REPEATED:
            break;
        case REQUEST_REFUSED:
            printf("Too many questions are waiting to show the message \"%s\"\n", message.title);
            break;
    }
}

uint32_t Message_Ask(const char* title, const char* text, const char* confirm, const char* cancel) {
    Message message = {};
    message.question = true;
    Copy(message.title, title);
    Copy(message.text, text);
    Copy(message.button, confirm);
    Copy(message.cancel, cancel);
    switch (Add(&message)) {
        case REQUEST_ADDED:
            Publish_Waiting();
            break;
        case REQUEST_REPEATED:
            break;
        case REQUEST_REFUSED:
            printf("Too many questions are waiting to ask \"%s\"\n", message.title);
            Publish_Answer(message.number, false);
            break;
    }
    return message.number;
}

bool Messages_Next(Message* message) {
    std::lock_guard<std::mutex> lock(s_mutex);
    Slot* oldest = nullptr;
    for (Slot& slot : s_slots) {
        if (slot.state == SLOT_WAITING && (oldest == nullptr || slot.message.number < oldest->message.number)) {
            oldest = &slot;
        }
    }
    if (oldest == nullptr) {
        return false;
    }
    oldest->state = SLOT_SHOWING;
    *message = oldest->message;
    return true;
}

void Messages_Closed(uint32_t number, bool confirmed) {
    bool question = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        for (Slot& slot : s_slots) {
            if (slot.state == SLOT_SHOWING && slot.message.number == number) {
                question = slot.message.question;
                slot.state = question ? SLOT_FREE : SLOT_CLOSED;
            }
        }
    }
    if (question) {
        Publish_Answer(number, confirmed);
    }
}
