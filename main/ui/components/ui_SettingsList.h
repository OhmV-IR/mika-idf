/**
 * @file ui_SettingsList.h
 * The list that SettingsScreen, all its pages and TimezoneScreen are made of: a title, rows of 272 x 56 px, and a mascot
 * below them.
 *
 *   lv_obj_t * list = ui_SettingsList_create(screen, "Sound");
 *   ui_SettingsList_add_slider(list, &VOLUME);
 *   ui_SettingsList_add_open(list, NULL, "Alarm sound", "Bells", on_alarm_sound, NULL);
 *
 * Four rows fit on the screen, and a slider takes the place of two. With more, the list scrolls and stops at whole rows.
 * Rows move to the right near the top and bottom, to keep their text inside the round glass.
 * Everything is deleted with the screen.
 *
 * WifiListScreen has the same list without the mascot, with rows of its own that come and go. RadioStationsScreen has it
 * with rows that draw themselves.
 */
#pragma once

#include <stdbool.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The title is copied. Call it once for a screen. */
lv_obj_t * ui_SettingsList_create(lv_obj_t * screen, const char * title);

/* For a page with fewer than four rows: moves the mascot from the bottom of the screen to right below the rows. Call it
 * again when a row was added, removed, hidden or shown. */
void ui_SettingsList_lift_mascot(lv_obj_t * list);

/* The same without the mascot, for a list that is not a settings page. */
lv_obj_t * ui_SettingsList_create_plain(lv_obj_t * screen, const char * title);

/* The same without the mascot and without scrolling, for a page whose few rows are only a part of it. */
lv_obj_t * ui_SettingsList_create_fixed(lv_obj_t * screen, const char * title);

/* Only the title, for a page that is not a list. */
lv_obj_t * ui_SettingsTitle_create(lv_obj_t * parent, const char * title);

/* ---- Rows ----
 * Each function adds a row below the others and returns it. Texts are copied, and end in dots if they do not fit. */

/* A row to tap. icon, value and user_data may be NULL. tapped gets LV_EVENT_CLICKED. */
lv_obj_t * ui_SettingsList_add_open(lv_obj_t * list, const lv_img_dsc_t * icon, const char * label, const char * value,
                                    lv_event_cb_t tapped, void * user_data);

/* A row to tap that chooses something. Mark the present choice with ui_SettingsRow_set_marked. */
lv_obj_t * ui_SettingsList_add_choice(lv_obj_t * list, const char * label, lv_event_cb_t tapped, void * user_data);

/* A row to tap with a switch on the right, off at first. icon may be NULL. tapped gets LV_EVENT_CLICKED, and the switch
 * changes only with ui_SettingsRow_set_on. */
lv_obj_t * ui_SettingsList_add_switch(lv_obj_t * list, const lv_img_dsc_t * icon, const char * label,
                                      lv_event_cb_t tapped, void * user_data);

/* A row that only shows something. */
lv_obj_t * ui_SettingsList_add_value(lv_obj_t * list, const char * label, const char * value);

typedef struct {
    const char * label;
    int lowest;                 /* Percent. The slider stops there */
    void (*moved)(int percent); /* For every step while the finger moves, so it must be quick */
    /* What the row shows as the value, such as decibels. NULL for the percent */
    void (*describe)(int percent, char * text, size_t size);
} ui_slider_t;

/* A slider from 0 to 100%. It keeps the pointer, so make slider a static constant. Set its value afterwards. */
lv_obj_t * ui_SettingsList_add_slider(lv_obj_t * list, const ui_slider_t * slider);

/* ---- Rows of a name over a line of text, as on TimezoneScreen and RadioStationsScreen ----
 * Such a row is one object that draws itself and keeps no texts, so that a list can have hundreds of them. */
typedef struct {
    const char * name;   /* Only read while the row is drawn */
    char text[48];       /* Below the name. Both are one line, and end in dots if they do not fit. If this is empty, the
                          * name is in the middle */
    bool tick, chevron;  /* On the right */
    bool bin;            /* Leaves room for ui_SettingsRow_add_bin on the right */
    const lv_img_dsc_t * icon;  /* On the left. NULL for none */
    lv_color_t icon_color;
} ui_detail_t;

typedef struct {
    void (*describe)(int i, ui_detail_t * detail);  /* Fills in row i. Asked each time it is drawn, so keep it quick */
    void (*tapped)(int i);                          /* May open another screen */
    void (*held)(int i);                            /* The finger stayed on it, which then is no tap. May be NULL */
} ui_details_t;

/* Adds count rows, numbered from 0, and returns the first. The others follow it among the children of the list. It keeps
 * the pointer, so make details a static constant. When what describe gives has changed, call lv_obj_invalidate(list). */
lv_obj_t * ui_SettingsList_add_details(lv_obj_t * list, int count, const ui_details_t * details);
/* A row without content, for one that looks like none of the above. Whatever goes into it needs
 * LV_OBJ_FLAG_IGNORE_LAYOUT. */
lv_obj_t * ui_SettingsList_add_empty(lv_obj_t * list);

/* Deletes a row. The rows below take its place */
void ui_SettingsList_remove(lv_obj_t * row);

/* ---- Changing rows ---- */
void ui_SettingsRow_set_label(lv_obj_t * row, const char * label);
void ui_SettingsRow_set_value(lv_obj_t * row, const char * value);  /* Only for a row that was made with a value */
void ui_SettingsRow_set_percent(lv_obj_t * row, int percent);       /* A slider. Does not call moved */
void ui_SettingsRow_set_marked(lv_obj_t * row, bool marked);        /* The present choice */
void ui_SettingsRow_set_on(lv_obj_t * row, bool on);                /* A switch */
/* A round bin at the right end, on a row that draws itself. It takes the touches in the last 56 x 56 px of the row, and
 * forget gets LV_EVENT_CLICKED. */
lv_obj_t * ui_SettingsRow_add_bin(lv_obj_t * row, lv_event_cb_t forget, void * user_data);
void ui_SettingsRow_set_visible(lv_obj_t * row, bool visible);      /* The rows below take its place */

/* ---- Scrolling ----
 * To come back to the same place after a page was opened from the list: keep lv_obj_get_scroll_y(list), and call this
 * when the list is made again. Goes no further than the list does. */
void ui_SettingsList_scroll_to(lv_obj_t * list, lv_coord_t y);

/* Nobody has used the list for a second, so its rows may change. */
bool ui_SettingsList_is_calm(lv_obj_t * list);

/* Scrolls to a row, if it is not on the screen already. */
void ui_SettingsList_show(lv_obj_t * list, const lv_obj_t * row);

#ifdef __cplusplus
}
#endif
