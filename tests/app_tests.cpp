// Tests for events and for starting services. See CMakeLists.txt for how to run them.
#include "Events.h"
#include "Services.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

static Event Battery(float volts) {
    Event event = {EVENT_BATTERY, {}};
    event.battery.volts = volts;
    return event;
}

static Event Clock(int second) {
    Event event = {EVENT_CLOCK, {}};
    event.clock = {};
    event.clock.tm_sec = second;
    return event;
}

// Must run first: nothing has been published yet
static void Latest_is_the_newest_event() {
    Event event;
    CHECK(!Events_Latest(EVENT_BATTERY, &event));
    Events_Publish(Battery(3.5f));
    Events_Publish(Battery(4.0f));
    CHECK(Events_Latest(EVENT_BATTERY, &event) && event.type == EVENT_BATTERY && event.battery.volts == 4.0f);
    CHECK(!Events_Latest(EVENT_CLOCK, &event));
}

static void Inbox_gets_only_what_it_asked_for() {
    EventInbox battery("battery", {EVENT_BATTERY});
    EventInbox both("both", {EVENT_BATTERY, EVENT_CLOCK});
    Events_Publish(Clock(7));
    Events_Publish(Battery(3.7f));

    Event event;
    CHECK(battery.Receive(&event, 0) && event.type == EVENT_BATTERY && event.battery.volts == 3.7f);
    CHECK(!battery.Receive(&event, 0));

    // In the order they were published
    CHECK(both.Receive(&event, 0) && event.type == EVENT_CLOCK && event.clock.tm_sec == 7);
    CHECK(both.Receive(&event, 0) && event.type == EVENT_BATTERY && event.battery.volts == 3.7f);
    CHECK(!both.Receive(&event, 0));
}

static void Full_inbox_drops_the_oldest() {
    EventInbox inbox("slow", {EVENT_CLOCK});
    const int capacity = (int)EventInbox::CAPACITY;
    for (int i = 0; i < capacity + 3; i++) {
        Events_Publish(Clock(i));
    }
    Event event;
    for (int i = 3; i < capacity + 3; i++) {
        CHECK(inbox.Receive(&event, 0) && event.clock.tm_sec == i);
    }
    CHECK(!inbox.Receive(&event, 0));
}

static void Destroyed_inbox_is_forgotten() {
    EventInbox first("first", {EVENT_CLOCK});
    {
        EventInbox gone("gone", {EVENT_CLOCK});
    }
    EventInbox last("last", {EVENT_CLOCK});
    Events_Publish(Clock(1));
    Event event;
    CHECK(first.Receive(&event, 0));
    CHECK(last.Receive(&event, 0));
}

static void Receive_waits_for_an_event() {
    using namespace std::chrono;
    EventInbox inbox("waiting", {EVENT_CLOCK});
    Event event;

    auto start = steady_clock::now();
    CHECK(!inbox.Receive(&event, 50));
    CHECK(steady_clock::now() - start >= milliseconds(50));

    for (uint32_t wait_ms : {(uint32_t)30000, EVENT_WAIT_FOREVER}) {
        start = steady_clock::now();
        std::thread publisher([] {
            std::this_thread::sleep_for(milliseconds(50));
            Events_Publish(Clock(9));
        });
        CHECK(inbox.Receive(&event, wait_ms) && event.clock.tm_sec == 9);
        CHECK(steady_clock::now() - start < seconds(10));
        publisher.join();
    }
}

static void Many_tasks_can_publish_at_once() {
    static const int publishers = 4, events_each = 5000;
    EventInbox inbox("busy", {EVENT_CLOCK});
    std::atomic<int> waiting(0);  // Kept below the capacity, so nothing may be dropped
    std::vector<std::thread> threads;
    for (int p = 0; p < publishers; p++) {
        threads.emplace_back([p, &waiting] {
            for (int i = 0; i < events_each; i++) {
                while (waiting.fetch_add(1) >= (int)EventInbox::CAPACITY) {
                    waiting--;
                    std::this_thread::yield();
                }
                Event event = Clock(i);
                event.clock.tm_hour = p;
                event.clock.tm_year = i * publishers + p;  // Shows if two events were mixed up
                Events_Publish(event);
            }
        });
    }
    int next[publishers] = {};
    int wrong = 0;
    for (int n = 0; n < publishers * events_each; n++) {
        Event event;
        if (!inbox.Receive(&event, 5000)) {
            CHECK(!"every event arrives");
            break;
        }
        waiting--;
        int p = event.clock.tm_hour, i = event.clock.tm_sec;
        if (p < 0 || p >= publishers || i != next[p]++ || event.clock.tm_year != i * publishers + p) {
            wrong++;
        }
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    CHECK(wrong == 0);
}

static void Inboxes_can_come_and_go_while_others_publish() {
    std::atomic<bool> stop(false);
    std::thread publisher([&stop] {
        while (!stop) {
            Events_Publish(Clock(1));
        }
    });
    std::atomic<int> missing(0);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; t++) {
        threads.emplace_back([&missing] {
            for (int i = 0; i < 500; i++) {
                EventInbox older("older", {EVENT_BATTERY});
                EventInbox newer("newer", {EVENT_CLOCK});
                Event event;
                if (!newer.Receive(&event, 5000)) {
                    missing++;
                }
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    stop = true;
    publisher.join();
    CHECK(missing == 0);
}

static std::string s_started;

static void Failing_service_does_not_stop_the_others() {
    const Service services[] = {
        {"A", [] { s_started += 'A'; return true; }},
        {"B", [] { s_started += 'B'; return false; }},
        {"C", []() -> bool { s_started += 'C'; throw std::runtime_error("no memory"); }},
        {"D", [] { s_started += 'D'; return true; }},
    };
    Services_Start(services, 4);
    CHECK(s_started == "ABCD");
}

int main() {
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Latest_is_the_newest_event);
    RUN(Inbox_gets_only_what_it_asked_for);
    RUN(Full_inbox_drops_the_oldest);
    RUN(Destroyed_inbox_is_forgotten);
    RUN(Receive_waits_for_an_event);
    RUN(Many_tasks_can_publish_at_once);
    RUN(Inboxes_can_come_and_go_while_others_publish);
    RUN(Failing_service_does_not_stop_the_others);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
