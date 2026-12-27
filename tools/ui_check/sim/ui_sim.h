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

/* The albums that CoverFlowScreen gets, and what it asked for */
typedef struct {
    int count, playing;  /* How many there are, and the one that plays or -1 */
    uint32_t first_id;   /* Added to their numbers. Raise it by 1 and count by 1, and each album moves on by a place */
    bool loading;        /* No cover is there yet */
    const char * song;   /* What they give as the song, or NULL for the usual */
    int played;          /* The album that a tap asked for */
    int held[8][2];      /* The album whose cover each slot keeps, plus 1. 0 for none. A small and a large one */
} ui_sim_albums_t;
extern ui_sim_albums_t ui_sim_albums;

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
 * to a value that no screen asks for: -1 for the first three, 0 for the others. For NowPlayingScreen it clears all */
typedef struct {
    int volume, brightness;
    int muted;
    int dim_after, off_after;
    int measured, resets; /* How often */
    int time_sets, date_sets;  /* How often the clock was set by hand */
    ui_date_time_t time;       /* To what, the last time. set_date leaves hour and minute 0 */
    int hour_24;               /* What the 24 hour display was last set to */
    int zones, zone_region, zone_city;     /* How often a time zone was chosen, and the last one */
    int todo_adds, todo_edits, todo_ticks, todo_full; /* How often */
    uint32_t todo_id;     /* Of the last edit or tick */
    bool todo_ticked;     /* By the last tick */
    char todo_text[64];   /* Of the last add or edit */
    int bass, mid, treble, volume_limit; /* tests.c sets these to 100 first, because 0 dB is asked for too */
    int tone_resets;                     /* How often */
    int plays, previous, nexts, shuffles, repeats, seeks; /* How often */
    int shuffle, repeat;
    uint32_t seek;
    int playlist_plays;   /* How often a playlist was chosen */
    uint32_t playlist;    /* The last one */
    int mood_skips;       /* How often */
    int mood_choices;     /* How often */
    ui_mood_t mood;       /* The last one */
    int messages_read;    /* How often */
    int mood_clears;      /* How often */
    int messages, ask_mood, bedtime; /* What they were last set to. tests.c sets these to -1 first */
} ui_sim_asked_t;
extern ui_sim_asked_t ui_sim_asked;

/* Shows on MessagesSettingsScreen what scenarios.c keeps as its settings */
void ui_sim_show_messages_settings(bool hour_24);

/* The weeks of moods that scenarios.c pretends there are: this one, the one before it, and so on. Without any, the date is
 * unknown and no day has a mood */
#define UI_SIM_WEEKS 3
extern ui_mood_week_t ui_sim_weeks[UI_SIM_WEEKS];
extern int ui_sim_week_count;

/* The to-do list that unlocks the colours of ColorPickerScreen, as scenarios.c pretends it is, and what was chosen there */
typedef struct {
    bool locked;
    int days;          /* In a row */
    int themes, hue;   /* How often a colour was kept, and the last one */
} ui_sim_colours_t;
extern ui_sim_colours_t ui_sim_colours;

/* The clock that scenarios.c pretends there is */
extern ui_date_time_t ui_sim_clock;
extern bool ui_sim_clock_unknown;

/* The time zones that scenarios.c pretends there are */
extern int ui_sim_zone_cities;     /* 0: those of the Figma frames. Otherwise so many in each region, with long names */
extern const char * ui_sim_zone_time;  /* NULL: the times of the frames */
void ui_sim_zone_choose(int region, int city);  /* A region of -1 means automatic */
