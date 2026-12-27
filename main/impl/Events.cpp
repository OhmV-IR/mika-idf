#include "Events.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <type_traits>

static_assert(std::is_trivially_copyable<Event>::value, "Event payloads must be plain data");
static_assert(sizeof(Event) <= 64, "Event payloads must be small, see Events.h");

// Held while using anything below, or the contents of any inbox. Must not be used before setup():
// on the ESP32 it is itself a global that needs constructing, possibly after another file's inbox.
static std::mutex s_mutex;

// The exception: a new inbox is added without the lock, so that inboxes can be global variables.
// constinit makes sure that it is ready before any constructor runs.
static constinit std::atomic<EventInbox*> s_inboxes = nullptr;

static Event s_latest[EVENT_TYPE_COUNT];
static std::bitset<EVENT_TYPE_COUNT> s_published;

void Events_Publish(const Event& event) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_latest[event.type] = event;
    s_published[event.type] = true;
    for (EventInbox* inbox = s_inboxes; inbox != nullptr; inbox = inbox->next) {
        if (inbox->types[event.type]) {
            inbox->Push(event);
        }
    }
}

bool Events_Latest(EventType type, Event* event) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (!s_published[type]) {
        return false;
    }
    *event = s_latest[type];
    return true;
}

EventInbox::EventInbox(const char* name, std::initializer_list<EventType> types) : name(name) {
    for (EventType type : types) {
        this->types[type] = true;
    }
    next = s_inboxes;
    while (!s_inboxes.compare_exchange_weak(next, this)) {
        // Another task added one first, and next is now that one
    }
}

EventInbox::~EventInbox() {
    std::lock_guard<std::mutex> lock(s_mutex);
    EventInbox* before = this;
    if (s_inboxes.compare_exchange_strong(before, next)) {
        return;
    }
    // Not the newest one, so another one links to it. Only this function, under the lock, changes links
    while (before->next != this) {
        before = before->next;
    }
    before->next = next;
}

void EventInbox::Push(const Event& event) {
    if (event.type == EVENT_SETTING) {
        // Dragging a slider changes a setting many times a second. The receiver gets the newest value from the setting,
        // so one event is enough, and the others would only push out different events
        for (size_t i = 0; i < count; i++) {
            const Event& waiting = queue[(first + i) % CAPACITY];
            if (waiting.type == EVENT_SETTING && waiting.setting == event.setting) {
                return;
            }
        }
    }
    if (count == CAPACITY) {
        first = (first + 1) % CAPACITY;
        count--;
        dropped++;
    }
    queue[(first + count) % CAPACITY] = event;
    count++;
    arrived.notify_one();
}

bool EventInbox::Receive(Event* event, uint32_t wait_ms) {
    size_t lost = 0;
    {
        std::unique_lock<std::mutex> lock(s_mutex);
        auto has_event = [this] { return count > 0; };
        if (wait_ms == EVENT_WAIT_FOREVER) {
            arrived.wait(lock, has_event);
        } else if (!arrived.wait_for(lock, std::chrono::milliseconds(wait_ms), has_event)) {
            return false;
        }
        *event = queue[first];
        first = (first + 1) % CAPACITY;
        count--;
        lost = dropped;
        dropped = 0;
    }
    if (lost > 0) {
        printf("%s fell behind and lost %u events\n", name, (unsigned)lost);
    }
    return true;
}
