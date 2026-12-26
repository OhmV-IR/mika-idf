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

/* What screens asked for last, for tests.c. Set by the callbacks in scenarios.c */
typedef struct {
    int brightness, dim_after, off_after;  /* 0: nothing */
    int measured, resets;                  /* How often */
    int zones, zone_region, zone_city;     /* How often a time zone was chosen, and the last one */
} ui_sim_asked_t;
extern ui_sim_asked_t ui_sim_asked;

/* The time zones that scenarios.c pretends there are */
extern int ui_sim_zone_cities;     /* 0: those of the Figma frames. Otherwise so many in each region, with long names */
extern const char * ui_sim_zone_time;  /* NULL: the times of the frames */
void ui_sim_zone_choose(int region, int city);  /* A region of -1 means automatic */
