/**
 * @file ui_CheckRow.h
 * One line of a checklist, Figma's CheckRow: a circle, which is filled when the line is ticked, and a text.
 * Tapping anywhere on the line ticks or unticks it. Figma shows no ticked line.
 *
 *   lv_obj_t * row = ui_CheckRow_create(screen, "MONDAY", false);
 *   lv_obj_set_pos(row, 123, 119);
 *   lv_obj_set_width(row, 140);  // 180 x 32 if not changed
 *   lv_obj_add_event_cb(row, on_tick, LV_EVENT_VALUE_CHANGED, NULL);  // After a tap
 *
 * The text is shown as given. Figma shows it in capitals.
 */
#pragma once

#include <stdbool.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

lv_obj_t * ui_CheckRow_create(lv_obj_t * parent, const char * text, bool ticked);

bool ui_CheckRow_is_ticked(const lv_obj_t * row);

/* Changes the text and the tick, without LV_EVENT_VALUE_CHANGED. */
void ui_CheckRow_set(lv_obj_t * row, const char * text, bool ticked);

/* For texts of any length: one that does not fit the row, as wide as it is now, ends in dots. Call it before
 * ui_CheckRow_set. */
void ui_CheckRow_cut_long_text(lv_obj_t * row);

#ifdef __cplusplus
}
#endif
