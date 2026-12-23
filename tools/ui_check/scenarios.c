/**
 * Screens and states the PC renderer can show. Add one row per Figma frame.
 * For a state, put the screen in that state after opening it:
 *
 *   static lv_obj_t * now_playing_paused(void)
 *   {
 *       open(&ui_NowPlayingScreen);
 *       ui_NowPlayingScreen_set_playing(false);
 *       return lv_scr_act();
 *   }
 *   { "NowPlayingScreen", "paused", now_playing_paused },
 *
 * Also define do-nothing versions of the callbacks declared in main/ui/ui_events.h
 * here; the real ones live in main/impl.
 */
#include "ui_sim.h"
#include "ui.h"

void ui_event_opened(void) {}

static lv_obj_t * open(const ui_screen_t * screen)
{
    ui_init();
    ui_open_now(screen);
    return lv_scr_act();
}

static lv_obj_t * welcome(void) { return open(&ui_WelcomeScreen); }
static lv_obj_t * clock_screen(void) { return open(&ui_ClockScreen); }
static lv_obj_t * quick_settings(void) { return open(&ui_QuickSettingsScreen); }

const ui_scenario_t ui_scenarios[] = {
    { "WelcomeScreen", "default", welcome },
    { "ClockScreen", "default", clock_screen },
    { "QuickSettingsScreen", "default", quick_settings },  /* Placeholder, so it is not in screens.json yet */
    { 0 }
};
