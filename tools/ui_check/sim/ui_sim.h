/** Scenario table: which screens and states the PC renderer can show. */
#pragma once
#include "lvgl.h"

typedef struct {
    const char * screen;
    const char * state;
    /* Builds the UI, puts it in this state and returns the screen to load. */
    lv_obj_t * (*open)(void);
} ui_scenario_t;

extern const ui_scenario_t ui_scenarios[]; /* ends with a zeroed entry */

/* What WifiStatusScreen asked for */
extern int ui_sim_wifi_cancels, ui_sim_wifi_retries;
extern bool ui_sim_wifi_forgotten; /* Retry has nothing to join */

/* What screens asked for last, for tests.c. Set by the callbacks in scenarios.c. tests.c first sets what it looks at
 * to a value that no screen asks for: -1 for the first three, 0 for the others */
typedef struct {
    int volume, brightness;
    int muted;
    int dim_after, off_after;
    int measured, resets; /* How often */
    int todo_adds, todo_edits, todo_ticks, todo_full; /* How often */
    uint32_t todo_id;     /* Of the last edit or tick */
    bool todo_ticked;     /* By the last tick */
    char todo_text[64];   /* Of the last add or edit */
} ui_sim_asked_t;
extern ui_sim_asked_t ui_sim_asked;
