/**
 * @file ui_relax.h
 * The relax session: goes through the activities in ACTIVITIES in ui_relax.c, in that order, and then opens
 * RelaxEndScreen. Each activity first shows its instruction, and then has RelaxControls to leave or skip it.
 *
 * An activity is a screen, in one file of its own. At the end of its create function it calls ui_Relax_begin, and when it
 * is done ui_Relax_finish. The session does the rest: the instruction, the controls, what comes next and the time.
 *
 *   static void start(void)            // The instruction has gone
 *   {
 *       ...show what belongs to the active phase and start moving
 *   }
 *
 *   static void create(lv_obj_t * screen)
 *   {
 *       ...add the content, which is still at rest
 *       ui_Relax_begin(screen, &(ui_relax_activity_t){ .instruction = text, .start = start, .waits = true });
 *   }
 *
 *   static void on_last_tap(lv_event_t * e)
 *   {
 *       ...show "You found all 5! :D"
 *       ui_Relax_finish(true);
 *   }
 *
 *   const ui_screen_t ui_RelaxFiveThingsScreen = { .name = "RelaxFiveThingsScreen", .create = create };
 *
 * Call these from the UI task only.
 */
#pragma once

#include "lvgl.h"
#include "ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* What fades away after 4 seconds or a tap. An object on the screen, with everything on it. NULL if all of it stays. */
    lv_obj_t * instruction;

    /* Optional: the active phase begins. From now on touches reach the activity's own widgets, and not before.
     * RelaxControls come on top of everything that exists after this, also of a widget that keeps all drags for itself.
     * A widget that is added later would cover them, so make it here and hide it. */
    void (*start)(void);

    /* True if the activity only goes on when the user touches it. After 5 minutes without a touch the session then ends.
     * False if it runs by itself. It must then call ui_Relax_finish at some time. */
    bool waits;
} ui_relax_activity_t;

/* Call it once at the end of the create function of an activity. Nothing needs to be undone when the screen closes. */
void ui_Relax_begin(lv_obj_t * screen, const ui_relax_activity_t * activity);

/* The activity is done. With a reaction, which the activity shows itself, the controls go, touches do nothing any more,
 * and the next activity comes after 2.5 seconds. Without, it comes at once. The screen still exists when this returns, so
 * it can be called from an event or a timer. While an alarm or a message covers the activity, the session waits.
 * Does nothing before the active phase, or a second time. */
void ui_Relax_finish(bool reaction);

/* Opens the first activity in place of the present screen, so that leaving the session goes back to the one before it. */
void ui_Relax_start(void);

/* True from the first activity to the end of the last one. The display must not dim then. See UiTask.cpp. */
bool ui_Relax_is_running(void);

#ifdef UI_SIM
/* For tests: these activities in place of the real ones, any number of them. NULL undoes it. They must stay in memory. */
void ui_Relax_set_activities(const ui_screen_t * const * activities, int count);
#endif

#ifdef __cplusplus
}
#endif
