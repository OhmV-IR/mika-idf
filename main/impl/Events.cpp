#include "Events.h"

#include <chrono>
#include <cstdio>
#include <mutex>
#include <type_traits>

static_assert(std::is_trivially_copyable<Event>::value, "Event payloads must be plain data");
static_assert(sizeof(Event) <= 64, "Event payloads must be small, see Events.h");

static std::mutex s_mutex;  // Held while using anything below, or the contents of any inbox
static EventInbox* s_inboxes = nullptr;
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
    std::lock_guard<std::mutex> lock(s_mutex);
    next = s_inboxes;
    s_inboxes = this;
}

EventInbox::~EventInbox() {
    std::lock_guard<std::mutex> lock(s_mutex);
    EventInbox** link = &s_inboxes;
    while (*link != this) {
        link = &(*link)->next;
    }
    *link = next;
}

void EventInbox::Push(const Event& event) {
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
