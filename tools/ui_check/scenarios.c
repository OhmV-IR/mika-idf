/**
 * Screens and states the PC renderer can show. Add one row per Figma frame.
 *
 *   static lv_obj_t * home_playing(void)
 *   {
 *       ui_init();
 *       ...put the screen in the "playing" state...
 *       return ui_HomeScreen;
 *   }
 *   { "HomeScreen", "playing", home_playing },
 *
 * Also define do-nothing versions of the hardware callbacks declared in
 * main/ui/ui_events.h here; the real ones live in main/impl.
 */
#include "ui_sim.h"
#include "ui.h"

const ui_scenario_t ui_scenarios[] = {
    { 0 }
};
