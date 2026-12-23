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
#include "screens/ui_CurvedTitleTestScreens.h"

void ui_event_opened(void) {}

static lv_obj_t * open(const ui_screen_t * screen)
{
    ui_init();
    ui_open_now(screen);
    return lv_scr_act();
}

/* Only the title of each frame. Their references are the Figma frames with the rest painted in the background colour */
static lv_obj_t * title_cover_flow(void) { return open(&ui_CurvedTitleTestScreens[0]); }
static lv_obj_t * title_to_do(void) { return open(&ui_CurvedTitleTestScreens[1]); }
static lv_obj_t * title_mood_intro(void) { return open(&ui_CurvedTitleTestScreens[2]); }
static lv_obj_t * title_mood_picker(void) { return open(&ui_CurvedTitleTestScreens[3]); }
static lv_obj_t * title_messages(void) { return open(&ui_CurvedTitleTestScreens[4]); }
static lv_obj_t * title_relax_start(void) { return open(&ui_CurvedTitleTestScreens[5]); }

static lv_obj_t * welcome(void) { return open(&ui_WelcomeScreen); }
static lv_obj_t * clock_screen(void) { return open(&ui_ClockScreen); }
static lv_obj_t * quick_settings(void) { return open(&ui_QuickSettingsScreen); }

const ui_scenario_t ui_scenarios[] = {
    { "WelcomeScreen", "default", welcome },
    { "CurvedTitle", "cover_flow", title_cover_flow },
    { "CurvedTitle", "to_do", title_to_do },
    { "CurvedTitle", "mood_intro", title_mood_intro },
    { "CurvedTitle", "mood_picker", title_mood_picker },
    { "CurvedTitle", "messages", title_messages },
    { "CurvedTitle", "relax_start", title_relax_start },
    { "ClockScreen", "default", clock_screen },
    { "QuickSettingsScreen", "default", quick_settings },  /* Placeholder, so it is not in screens.json yet */
    { 0 }
};
