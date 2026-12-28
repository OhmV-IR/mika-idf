/**
 * @file ui_comp.h
 * Declarations for reusable widgets shared between screens.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * UI_NAME(obj, "Figma layer name") links an object to its Figma layer so that
 * tools/ui_check can compare the two, and tools/bench can touch it. It does nothing in normal firmware.
 */
#ifdef UI_SIM
void ui_sim_name(lv_obj_t * obj, const char * name);
#define UI_NAME(obj, name) ui_sim_name((obj), (name))
#elif CONFIG_BENCH
#include "../ui_bench.h"
#define UI_NAME(obj, name) ui_bench_name((obj), (name))
#else
#define UI_NAME(obj, name) ((void)0)
#endif

/**
 * UI_ERROR(format, ...) is for mistakes in the code of a screen, such as text that its font cannot show. It fails
 * tools/ui_check. The firmware carries on, so do something sensible after it.
 */
#ifdef UI_SIM
void ui_sim_error(const char * format, ...);
#define UI_ERROR(...) ui_sim_error(__VA_ARGS__)
#else
#define UI_ERROR(...) LV_LOG_WARN(__VA_ARGS__)
#endif

/**
 * Adds a label for a Figma text layer whose text is taller than the layer. A label would cut that off, so it sits in an
 * object of the layer's size. Returns the label. Give lv_obj_get_parent(label) the UI_NAME.
 */
lv_obj_t * ui_add_text(lv_obj_t * parent, lv_style_t * style, const char * text,
                       lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height);

/* A length of time, such as "10 min", "1 h 30 min" or "45 s" */
void ui_format_duration(char * text, size_t size, uint32_t seconds);

/* A time of day, such as "7:41 PM", or "19:41" with the 24-hour display */
void ui_format_time(char * text, size_t size, int hour, int minute, bool hour_24);

/* A finger is on the screen. Whatever appeared under it now, such as a row in place of a button, would take its tap. */
bool ui_is_touched(void);

/* One line of text in the middle of a width, which ends in dots if it does not fit. font is that of the style. Set the text
 * with lv_label_set_text, not static, because the dots are written into it. */
lv_obj_t * ui_add_line(lv_obj_t * parent, lv_style_t * style, const lv_font_t * font, lv_coord_t x, lv_coord_t y,
                       lv_coord_t width);

/* A button 48 px high. main is for the one that goes on: dark, with light text. The text is not copied. The label is the
 * button's only child. */
lv_obj_t * ui_add_button(lv_obj_t * parent, const char * text, lv_coord_t x, lv_coord_t y, lv_coord_t width, bool main,
                         lv_event_cb_t clicked);

/**
 * For a screen that has nothing to list: a message in the middle, with a line break where Figma has one, and a button
 * below it. y is that of the Figma layer. They get the names "Message", "MainButton" and "MainLabel". The texts are not
 * copied.
 */
void ui_add_message(lv_obj_t * screen, const char * text, lv_coord_t y);
void ui_add_main_button(lv_obj_t * screen, const char * text, lv_coord_t y, lv_event_cb_t clicked);

#ifdef __cplusplus
}
#endif
