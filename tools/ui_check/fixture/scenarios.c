#include "ui_sim.h"
#include "fixture.h"

static lv_obj_t * good(void)    { return fixture_create(FIX_GOOD); }
static lv_obj_t * moved(void)   { return fixture_create(FIX_MOVED); }
static lv_obj_t * color(void)   { return fixture_create(FIX_COLOR); }
static lv_obj_t * missing(void) { return fixture_create(FIX_MISSING); }

const ui_scenario_t ui_scenarios[] = {
    { "Fixture", "good", good },
    { "Fixture", "moved", moved },
    { "Fixture", "color", color },
    { "Fixture", "missing", missing },
    { 0 }
};
