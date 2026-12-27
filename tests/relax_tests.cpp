// Tests for the relax session: its phases, its order with any number of activities, and how it ends by itself.
// See CMakeLists.txt for how to run them.
#include "ui_relax_logic.h"

#include <cstdio>
#include <initializer_list>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

static constexpr uint32_t TICK = 20;

// Lets time go by until something is to be done, and returns how long that took, or -1 if nothing was
static int Until(ui_relax_logic_t* logic, ui_relax_step_t step, uint32_t most, bool hidden = false) {
    for (uint32_t passed = TICK; passed <= most; passed += TICK) {
        const ui_relax_step_t now = ui_relax_logic_pass(logic, TICK, hidden, false);
        if (now != UI_RELAX_STAY) {
            CHECK(now == step);
            return static_cast<int>(passed);
        }
    }
    return -1;
}

static ui_relax_logic_t Opened(bool waits, int index = 0, int count = 1, bool instructs = true) {
    ui_relax_logic_t logic;
    ui_relax_logic_open(&logic, index, count, instructs, waits);
    return logic;
}

static ui_relax_logic_t Active(bool waits) {
    ui_relax_logic_t logic = Opened(waits);
    CHECK(Until(&logic, UI_RELAX_FADE, 5000) == UI_RELAX_INSTRUCTION_MS);
    CHECK(Until(&logic, UI_RELAX_BEGIN, 1000) == UI_RELAX_FADE_MS);
    return logic;
}

static void Any_number_of_activities_come_in_order_and_then_the_end() {
    for (const int count : {0, 1, 2, 6, 50}) {
        int opened = 0;
        for (int index = ui_relax_after(-1, count); index != UI_RELAX_END;) {
            CHECK(index == opened++ && index < count);
            ui_relax_logic_t logic = Opened(true, index, count);
            ui_relax_logic_tap(&logic);
            CHECK(Until(&logic, UI_RELAX_FADE, 100) >= 0 && Until(&logic, UI_RELAX_BEGIN, 1000) >= 0);
            if (index % 2) {
                CHECK(ui_relax_logic_finish(&logic, false));
            } else {
                ui_relax_logic_skip(&logic);
            }
            CHECK(ui_relax_logic_is_running(&logic));
            CHECK(Until(&logic, UI_RELAX_NEXT, 100) == TICK);
            CHECK(ui_relax_logic_is_running(&logic));  // Also until the next one is open
            index = logic.next;
        }
        CHECK(opened == count);
    }
}

static void The_instruction_stays_4_seconds_or_until_a_tap() {
    ui_relax_logic_t logic = Active(true);  // Checks the times
    ui_relax_logic_tap(&logic);             // Too late to mean anything
    CHECK(Until(&logic, UI_RELAX_NEXT, 60 * 1000) == -1);

    logic = Opened(true);
    CHECK(Until(&logic, UI_RELAX_FADE, 1000) == -1);
    ui_relax_logic_tap(&logic);
    CHECK(Until(&logic, UI_RELAX_FADE, 1000) == TICK);
    ui_relax_logic_tap(&logic);  // A second one shortens nothing
    CHECK(Until(&logic, UI_RELAX_BEGIN, 1000) == UI_RELAX_FADE_MS);
}

static void Without_an_instruction_it_begins_as_soon_as_it_is_seen() {
    ui_relax_logic_t logic = Opened(true, 0, 1, false);
    CHECK(Until(&logic, UI_RELAX_BEGIN, 1000, true) == -1);
    CHECK(Until(&logic, UI_RELAX_BEGIN, 1000) == TICK);
    CHECK(ui_relax_logic_finish(&logic, false));
}

static void An_activity_finishes_once_and_only_in_its_active_phase() {
    ui_relax_logic_t logic = Opened(false);
    CHECK(!ui_relax_logic_finish(&logic, false));
    CHECK(Until(&logic, UI_RELAX_FADE, 5000) == UI_RELAX_INSTRUCTION_MS);
    CHECK(!ui_relax_logic_finish(&logic, false));

    logic = Active(false);
    CHECK(ui_relax_logic_finish(&logic, true));
    CHECK(!ui_relax_logic_finish(&logic, false));
    CHECK(Until(&logic, UI_RELAX_NEXT, 5000) == UI_RELAX_REACTION_MS);
    CHECK(ui_relax_logic_pass(&logic, TICK, false, false) == UI_RELAX_NEXT);  // Until it is done
}

static void Leaving_and_skipping_work_in_every_phase() {
    for (int phase = 0; phase < 4; phase++) {
        for (const bool leave : {true, false}) {
            ui_relax_logic_t logic = Opened(true);
            if (phase >= 1) CHECK(Until(&logic, UI_RELAX_FADE, 5000) >= 0);
            if (phase >= 2) CHECK(Until(&logic, UI_RELAX_BEGIN, 5000) >= 0);
            if (phase >= 3) CHECK(ui_relax_logic_finish(&logic, true));
            if (leave) {
                ui_relax_logic_leave(&logic);
                ui_relax_logic_skip(&logic);  // Leaving wins
            } else {
                ui_relax_logic_skip(&logic);
            }
            CHECK(ui_relax_logic_is_running(&logic) == !leave);
            CHECK(ui_relax_logic_pass(&logic, TICK, false, false) == (leave ? UI_RELAX_LEAVE : UI_RELAX_NEXT));
        }
    }
}

static void It_ends_after_5_minutes_without_a_touch() {
    ui_relax_logic_t logic = Active(true);
    CHECK(Until(&logic, UI_RELAX_LEAVE, 299 * 1000 - 4400) == -1);
    CHECK(ui_relax_logic_pass(&logic, TICK, false, true) == UI_RELAX_STAY);  // A touch: from the start
    CHECK(Until(&logic, UI_RELAX_LEAVE, 400 * 1000) == UI_RELAX_UNTOUCHED_MS);
    CHECK(!ui_relax_logic_is_running(&logic));

    // One that runs by itself has no limit
    logic = Active(false);
    CHECK(Until(&logic, UI_RELAX_LEAVE, 3600 * 1000) == -1);
    CHECK(ui_relax_logic_is_running(&logic));
}

static void Time_stands_still_while_it_is_hidden_but_not_for_ever() {
    ui_relax_logic_t logic = Opened(false);
    CHECK(Until(&logic, UI_RELAX_FADE, 60 * 1000, true) == -1);
    CHECK(Until(&logic, UI_RELAX_FADE, 5000) == UI_RELAX_INSTRUCTION_MS);
    CHECK(Until(&logic, UI_RELAX_BEGIN, 5000) >= 0);

    // What was finished or skipped below an alarm waits for its end
    ui_relax_logic_finish(&logic, false);
    CHECK(Until(&logic, UI_RELAX_NEXT, 60 * 1000, true) == -1);
    CHECK(ui_relax_logic_pass(&logic, TICK, false, false) == UI_RELAX_NEXT);

    // Forgotten below something: the screen may go dark at once, and the session goes when it can be seen again
    logic = Active(false);
    CHECK(Until(&logic, UI_RELAX_LEAVE, UI_RELAX_UNTOUCHED_MS - TICK, true) == -1);
    CHECK(ui_relax_logic_is_running(&logic));
    CHECK(ui_relax_logic_pass(&logic, TICK, true, false) == UI_RELAX_STAY);
    CHECK(!ui_relax_logic_is_running(&logic));
    CHECK(ui_relax_logic_pass(&logic, TICK, true, true) == UI_RELAX_STAY);  // Too late to go on
    CHECK(ui_relax_logic_pass(&logic, TICK, false, true) == UI_RELAX_LEAVE);
}

int main() {
#define RUN(test) (printf("%s\n", #test), test())
    RUN(Any_number_of_activities_come_in_order_and_then_the_end);
    RUN(The_instruction_stays_4_seconds_or_until_a_tap);
    RUN(Without_an_instruction_it_begins_as_soon_as_it_is_seen);
    RUN(An_activity_finishes_once_and_only_in_its_active_phase);
    RUN(Leaving_and_skipping_work_in_every_phase);
    RUN(It_ends_after_5_minutes_without_a_touch);
    RUN(Time_stands_still_while_it_is_hidden_but_not_for_ever);
    if (s_failures != 0) {
        printf("%d checks FAILED\n", s_failures);
        return 1;
    }
    printf("All passed\n");
    return 0;
}
