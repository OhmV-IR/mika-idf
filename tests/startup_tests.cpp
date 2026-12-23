// Tests that inboxes work however a service declares them. See refusing_mutex.h.
#include "Events.h"

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("line %d: CHECK(%s) FAILED\n", __LINE__, #condition);    \
            return 1;                                                       \
        }                                                                   \
    } while (0)

static EventInbox s_first("first", {EVENT_CLOCK});
static EventInbox s_second("second", {EVENT_CLOCK});

int main() {
    g_started = true;
    static EventInbox in_function("in function", {EVENT_CLOCK});

    Event event = {EVENT_CLOCK, {}};
    event.clock = {};
    event.clock.tm_sec = 5;
    Events_Publish(event);

    for (EventInbox* inbox : {&s_first, &s_second, &in_function}) {
        Event received;
        CHECK(inbox->Receive(&received, 0) && received.clock.tm_sec == 5);
        CHECK(!inbox->Receive(&received, 0));
    }
    printf("All passed\n");
    return 0;
}
