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
 * One that moves or ends by itself, such as RelaxColorsScreen, also gives .tick = tick, and takes its time only from that:
 *
 *   static uint32_t s_time;            // ms in the active phase. Set it to 0 in start: "Again" opens the activity again
 *
 *   static void tick(uint32_t ms)      // Not called while quick settings, an alarm or a message covers it
 *   {
 *       s_time += ms;
 *       ...show what belongs to s_time
 *       if(s_time >= 30 * 1000) ui_Relax_finish(false);
 *   }
 *
 * A widget that follows a finger must not have LV_OBJ_FLAG_GESTURE_BUBBLE. With it, a line to the right would go back.
 *
 * An lv_timer or lv_anim goes on while something covers the activity, so the user would miss a part of it, and it could
 * end unseen. Use those only for something short, such as a reaction.
 *
 * An activity that makes its own lv_timer must delete it in destroy of its ui_screen_t, and so too an lv_anim whose var is
 * not a widget. LVGL does not delete these with the screen, and they would go on with widgets that are gone.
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
    /* What fades away after 4 seconds or a tap. An object on the screen, with everything on it. NULL if all of it stays:
     * the active phase then begins as soon as the screen is there, so that the first tap already counts. */
    lv_obj_t * instruction;

    /* Optional: the active phase begins. From now on touches reach the activity's own widgets, and not before.
     * RelaxControls come on top of everything that exists after this, also of a widget that keeps all drags for itself.
     * A widget that is added later would cover them, so make it here and hide it. */
    void (*start)(void);

    /* Optional: ms of the active phase went by, which is about 20 but can be more. So add them up, and don't count calls.
     * Called only in the active phase, after start, and not while the activity cannot be seen: while an overlay such as
     * quick settings, an alarm, a message or the screensaver covers it or slides, or while the display is off. That time
     * is not passed on later either, so an activity that only moves here stands still and then goes on where it was.
     * It can call ui_Relax_finish, and is not called again after that. */
    void (*tick)(uint32_t ms);

    /* True if the activity only goes on when the user touches it. After 5 minutes without a touch the session then ends.
     * False if it runs by itself. It must then call ui_Relax_finish at some time, from tick. While it cannot be seen, the
     * 5 minutes count for both. */
    bool waits;
} ui_relax_activity_t;

/* Call it once at the end of the create function of an activity. What this makes is gone with the screen, however that
 * closes. What the activity makes itself, apart from widgets, is for its destroy function: see above. */
void ui_Relax_begin(lv_obj_t * screen, const ui_relax_activity_t * activity);

/* The activity is done. With a reaction, which the activity shows itself, the controls go, touches do nothing any more,
 * and the next activity comes after 2.5 seconds. A finger that is down then sends the activity only LV_EVENT_PRESS_LOST,
 * when it is lifted. Without a reaction, the next activity comes at once. The screen still exists when this returns, so
 * it can be called from an event or a timer. While something covers the activity, the session waits.
 * Does nothing before the active phase, or a second time. */
void ui_Relax_finish(bool reaction);

/* Opens the first activity in place of the present screen, so that leaving the session goes back to the one before it. */
void ui_Relax_start(void);

/* True from the first activity to the end of the last one. The display must not dim then. See UiTask.cpp. */
bool ui_Relax_is_running(void);

/* True while an activity is open. A session that ended below something, or in the dark, no longer runs, but its activity
 * is there until it can be seen again. Nothing may open above it before that, or a way back would lead into it. */
bool ui_Relax_is_open(void);

/* Whether the display is off, which the user can do at any time. The session then stands still, as when it is covered.
 * For UiTask.cpp. */
void ui_Relax_set_dark(bool dark);

#ifdef UI_SIM
/* For tests: these activities in place of the real ones, any number of them. NULL undoes it. They must stay in memory. */
void ui_Relax_set_activities(const ui_screen_t * const * activities, int count);
#endif

#ifdef __cplusplus
}
#endif
