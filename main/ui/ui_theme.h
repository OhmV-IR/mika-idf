/**
 * @file ui_theme.h
 * The colours, fonts and text styles every screen shares. Values come from Figma.
 *
 * Add a colour:     a field in ui_colors_t, and its value in ui_theme_init() in ui_theme.c.
 * Add a text style: a line here, and one in ui_theme_apply() in ui_theme.c.
 * Add a font size:  see fonts/make_fonts.py, then declare the font here.
 *
 * Put something here once two screens use it. A size or colour only one screen has can stay in that screen.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Colours ----
 * Use these instead of lv_color_hex() in screens, so that a theme can change them. */
typedef struct {
    lv_color_t background;
    lv_color_t text;         /* Black */
    lv_color_t text_blue;    /* Titles and secondary text */
    lv_color_t icon;         /* Dark icons and outlines */
    lv_color_t track;        /* The empty part of sliders, progress bars and rings */
    lv_color_t error;        /* The cross on something that failed */
    lv_color_t key;          /* Keyboard keys */
    lv_color_t keyboard;     /* Behind the keys */
    lv_color_t mood_sad;
    lv_color_t mood_neutral;
    lv_color_t mood_happy;

    /* See-through in Figma. These are the solid colours they make on the background, which draw faster */
    lv_color_t accent;       /* #4E65AB at 49%: pale icons, lines, the filled part of sliders */
    lv_color_t accent_soft;  /* #3E64D5 at 13%: round buttons, the filled part of rings */
    lv_color_t accent_mid;   /* #2550D0 at 22%: playlist dots */
    lv_color_t tint;         /* #2550D0, to lay over another colour with little opacity: the bin of a Wi-Fi row */
} ui_colors_t;

extern ui_colors_t ui_colors;

/* ---- Styles ----
 * lv_obj_add_style(label, &ui_style_text_title, 0);
 * Each text style sets the font and its usual colour. For black text, add ui_style_text_black after it.
 * Where Figma has 5% letter spacing, set text_letter_space on the label: 1 px, or 2 px from size 30. */
extern lv_style_t ui_style_screen;            /* Background colour. The screen manager adds it to every screen */

/* A row of settings. ui_SettingsList adds them */
extern lv_style_t ui_style_row;
extern lv_style_t ui_style_row_pressed;
extern lv_style_t ui_style_row_marked;        /* The present choice */
extern lv_style_t ui_style_row_button;        /* A round button at the end of a row */
extern lv_style_t ui_style_row_button_pressed;

extern lv_style_t ui_style_text_time;         /* 39.375 blue   The time on ClockScreen */
extern lv_style_t ui_style_text_digits;       /* 38.25  blue   Hour and minute pickers */
extern lv_style_t ui_style_text_instruction;  /* 33.75  blue   Large text on the relax screens */
extern lv_style_t ui_style_text_step;         /* 30.375 blue   "Hour" and "Minute" above the pickers */
extern lv_style_t ui_style_text_title;        /* 28.125 blue   Screen titles */
extern lv_style_t ui_style_text_body;         /* 22.5   blue   Paragraphs */
extern lv_style_t ui_style_text_key;          /* 20     black  Keyboard keys */
extern lv_style_t ui_style_text_label;        /* 16.875 blue   List rows, song title, speech bubbles. Also for 17 */
extern lv_style_t ui_style_text_small;        /* 12     blue   Artist, elapsed time */
extern lv_style_t ui_style_text_black;        /* Only the colour */

/* ---- Fonts ----
 * Styles above cover most text. For the rest: lv_obj_set_style_text_font(label, &ui_font_mogra_19, 0);
 * A label is as tall as the line height, the same as a Figma text layer whose line height is "Auto". */
LV_FONT_DECLARE(ui_font_mogra_12);
LV_FONT_DECLARE(ui_font_mogra_14);            /* 13.5 */
LV_FONT_DECLARE(ui_font_mogra_15);            /* 14.625 */
LV_FONT_DECLARE(ui_font_mogra_17);            /* 16.875 */
LV_FONT_DECLARE(ui_font_mogra_17_spaced);     /* 16.875 with Figma's 5% letter spacing in it, for long text */
LV_FONT_DECLARE(ui_font_mogra_19);            /* 19.125 */
LV_FONT_DECLARE(ui_font_mogra_20);
LV_FONT_DECLARE(ui_font_mogra_23);            /* 22.5 */
LV_FONT_DECLARE(ui_font_mogra_28);            /* 28.125 */
LV_FONT_DECLARE(ui_font_mogra_30);            /* 30.375 */
LV_FONT_DECLARE(ui_font_mogra_34);            /* 33.75 */
LV_FONT_DECLARE(ui_font_mogra_38);            /* 38.25 */
LV_FONT_DECLARE(ui_font_mogra_39);            /* 39.375 */
LV_FONT_DECLARE(ui_font_festive_79);          /* 78.75, "hello" */

/* Sets the colours and makes the styles. ui_init() calls it before any screen opens. */
void ui_theme_init(void);

/* Makes the styles again after ui_colors changed, and redraws what is on screen. */
void ui_theme_apply(void);

#ifdef __cplusplus
}
#endif
