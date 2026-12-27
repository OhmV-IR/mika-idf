/**
 * @file ui_relax_logic.h
 * When a relax session moves on: the phases of one activity, and which activity comes next. Only ui_relax.c and the tests
 * use it. Everything else uses ui_relax.h.
 *
 * Plain C without LVGL, and the caller passes the time in, so that tests/relax_tests.cpp can run it on a PC.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_RELAX_INSTRUCTION_MS 4000             /* Or until a tap */
#define UI_RELAX_FADE_MS        400              /* Then the instruction fades for so long */
#define UI_RELAX_REACTION_MS    2500             /* How long "You found all 5! :D" and the like stay */
#define UI_RELAX_UNTOUCHED_MS   (5 * 60 * 1000)  /* Then a forgotten session ends */

#define UI_RELAX_END (-1)  /* In place of an activity: the end screen */

typedef enum {
    UI_RELAX_STAY,   /* Nothing to do */
    UI_RELAX_FADE,   /* Let the instruction fade */
    UI_RELAX_BEGIN,  /* The instruction has gone: the active phase begins */
    UI_RELAX_NEXT,   /* Open activity number next, or the end screen */
    UI_RELAX_LEAVE,  /* Go back to where the session was opened */
} ui_relax_step_t;

typedef enum { UI_RELAX_SHOWING, UI_RELAX_FADING, UI_RELAX_ACTIVE, UI_RELAX_REACTING } ui_relax_phase_t;

typedef struct {
    int next;            /* The activity after this one, or UI_RELAX_END */
    bool waits;          /* This one waits for touches */
    ui_relax_phase_t phase;
    uint32_t time;       /* ms in this phase */
    uint32_t untouched;  /* ms */
    ui_relax_step_t leaving;  /* UI_RELAX_NEXT or UI_RELAX_LEAVE once that is decided */
} ui_relax_logic_t;

/* The activity after number index of count, or UI_RELAX_END. After -1 comes the first. */
int ui_relax_after(int index, int count);

/* Activity number index of count has opened. Without an instruction, its active phase begins as soon as it is seen. */
void ui_relax_logic_open(ui_relax_logic_t * logic, int index, int count, bool instructs, bool waits);

void ui_relax_logic_tap(ui_relax_logic_t * logic);  /* Ends the instruction */
bool ui_relax_logic_finish(ui_relax_logic_t * logic, bool reaction);  /* False, and nothing happens, outside the active phase */
void ui_relax_logic_skip(ui_relax_logic_t * logic);
void ui_relax_logic_leave(ui_relax_logic_t * logic);

/* ms went by. hidden: the activity cannot be seen, because something such as an alarm or quick settings covers it, or
 * because the display is off. It then stands still, but a session that nobody touches still ends. touched: the user
 * touched the display in that time.
 * UI_RELAX_NEXT and UI_RELAX_LEAVE are returned again until another activity opens. */
ui_relax_step_t ui_relax_logic_pass(ui_relax_logic_t * logic, uint32_t ms, bool hidden, bool touched);

/* False once the session ends. The screen may go dark then, also while something still hides the activity. */
bool ui_relax_logic_is_running(const ui_relax_logic_t * logic);

#ifdef __cplusplus
}
#endif
