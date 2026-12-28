/**
 * @file ui_screen.h
 * The screen manager: opens and closes screens, slides between them and handles swipes.
 * "Adding a screen" in docs/feature-design.md shows how to use it.
 *
 * Only one screen and one overlay exist at a time, so each can use most of the 32 KB LVGL heap.
 * Opening a screen deletes the one before it. An overlay is shown on top of a screen, which stays.
 * A message is shown on top of both, needs about 1 KB, and leaves them as they are.
 * The screensaver also leaves them as they are, and is below a message.
 * RingingScreen leaves all of these as they are, and is above them.
 *
 * Call these from the UI task only.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ui_screen {
    const char * name;                /* The Figma frame, such as "ClockScreen" */

    /* Adds the content to an empty 360 x 360 object with the background colour. */
    void (*create)(lv_obj_t * screen);

    /* Optional: runs just before the content is deleted. Delete timers here. Widgets are deleted for you. */
    void (*destroy)(void);

    /* Optional: return true if the screen used the swipe. Otherwise a swipe right goes back.
     * Swiping down opens quick settings, and is not passed on.
     * A widget keeps drags for itself, in every direction, with
     * lv_obj_clear_flag(widget, LV_OBJ_FLAG_GESTURE_BUBBLE); */
    bool (*swipe)(lv_dir_t direction);

    /* Optional: another screen to open in its place now, or NULL for this one. ui_open_over does not ask. */
    const struct ui_screen * (*instead)(void);

    bool overlay;                     /* Shown on top of the current screen, and closed by swiping up */
    bool message;                     /* On top of the screen and the overlay, one at a time. Only for ui_MessageDialog
                                       * and ui_LowBatteryScreen */
    bool screensaver;                 /* Covers the screen and the overlay, which stay as they are, and stays below a
                                       * message. Appears at once. Only for ui_Screensaver */
    bool ringing;                     /* Covers everything, also what opens later, and leaves it all as it is. Appears at
                                       * once, and no swipe closes it. Only for ui_RingingScreen */
} ui_screen_t;

/* Opens a screen or overlay, sliding it in. A screen that is already in the history goes back to it. */
void ui_open(const ui_screen_t * screen);

/* The same, without sliding. */
void ui_open_now(const ui_screen_t * screen);

/* Opens a screen so that going back from it leads to below, whatever was open before. Slides it in. */
void ui_open_over(const ui_screen_t * screen, const ui_screen_t * below);

/* Opens a screen in place of the present one, so that going back from it leads to where that one would have gone. Fades
 * from one to the other. A finger that is on the screen now does nothing to the new one until it is lifted. */
void ui_replace(const ui_screen_t * screen);

/* A finger that is on the screen now presses and swipes nothing until it is lifted. For a screen change that a button
 * makes, which can come while a finger rests on the glass. Does nothing while RingingScreen covers what changes. */
void ui_ignore_touch(void);

/* The same, also on RingingScreen. Use this and not lv_indev_wait_release, which leaves a list scrolling. */
void ui_drop_touch(void);

/* Going back no longer leads to this screen, if it was open before the present one. For the steps of something that is
 * finished, such as a question that was answered. */
void ui_forget(const ui_screen_t * screen);

/* Closes the overlay if there is one, otherwise goes back to the previous screen, if any. */
void ui_back(void);

/* Closes the message. Only for ui_MessageDialog and ui_LowBatteryScreen, because whoever asked for a message must be
 * told. */
void ui_close_message(void);

/* Removes the screensaver, if it is there. What it covered is as it was left. ui_back() does not do this: a screen below
 * it that goes back by itself must go back, not uncover itself. */
void ui_close_screensaver(void);

/* Removes RingingScreen, if it is there. What it covered is as it was left, or as it has changed since. Only
 * ui_RingingScreen_show and tools that show another screen call this. */
void ui_close_ringing(void);

/* True while an overlay is on top of the screen. ui_back() then closes that, and not the screen. */
bool ui_has_overlay(void);

/* True while anything is on top of the screen: an overlay, a message, the screensaver or RingingScreen. */
bool ui_is_covered(void);

/* True while the screen's widgets exist. Functions that change a screen from outside must check this first. */
bool ui_is_open(const ui_screen_t * screen);

/* Called once by ui_init(). swipe_down is the overlay that swiping down opens. */
void ui_screen_init(const ui_screen_t * swipe_down);

/* Makes the present screen the first, so that there is nothing to go back to. */
void ui_screen_forget_history(void);

#if defined(UI_SIM) || CONFIG_UI_SCREENSHOT
/* For measuring: calls picture before and after making the picture of a screen, and slide when one starts and ends.
 * NULL stops it. */
void ui_screen_watch(void (*picture)(bool starts), void (*slide)(bool starts));

/* For tests: the pixels of picture 0 or 1 of the last slide. They stay in memory after it. */
const lv_color_t * ui_screen_picture(int i);
#endif

#ifdef __cplusplus
}
#endif
