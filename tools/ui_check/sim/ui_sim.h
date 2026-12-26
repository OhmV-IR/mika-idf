/** Scenario table: which screens and states the PC renderer can show. */
#pragma once
#include "lvgl.h"
#include "ui_events.h"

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

/* What WifiListScreen and WifiStatusScreen asked for besides: how often, and with what the last time */
typedef struct {
    int scans, joins, saved_joins, forgets;
    char name[33], password[65];
    bool forgets_password;
} ui_sim_wifi_t;
extern ui_sim_wifi_t ui_sim_wifi;

/* What screens asked for last, for tests.c. Set by the callbacks in scenarios.c. tests.c first sets what it looks at
 * to a value that no screen asks for: -1 for the first three, 0 for the others */
typedef struct {
    int volume, brightness;
    int muted;
    int dim_after, off_after;
    int measured, resets; /* How often */
    int time_sets, date_sets;  /* How often the clock was set by hand */
    ui_date_time_t time;       /* To what, the last time. set_date leaves hour and minute 0 */
    int hour_24;               /* What the 24 hour display was last set to */
    int zones, zone_region, zone_city;     /* How often a time zone was chosen, and the last one */
} ui_sim_asked_t;
extern ui_sim_asked_t ui_sim_asked;

/* The clock that scenarios.c pretends there is */
extern ui_date_time_t ui_sim_clock;
extern bool ui_sim_clock_unknown;

/* The time zones that scenarios.c pretends there are */
extern int ui_sim_zone_cities;     /* 0: those of the Figma frames. Otherwise so many in each region, with long names */
extern const char * ui_sim_zone_time;  /* NULL: the times of the frames */
void ui_sim_zone_choose(int region, int city);  /* A region of -1 means automatic */
