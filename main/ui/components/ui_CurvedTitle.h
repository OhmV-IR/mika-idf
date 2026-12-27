/**
 * @file ui_CurvedTitle.h
 * A title that follows the round edge of the screen, as text on a path does in Figma.
 *
 *   lv_obj_t * title = ui_CurvedTitle_create(screen, &(ui_curved_title_t){
 *       .text = "How is your", .style = &ui_style_text_title, .size = 28.125f,
 *       .x = 86.625f, .y = 22.5f, .width = 184.5f, .height = 87.75f,
 *   });
 *   UI_NAME(title, "QuestionLine1");
 *
 * The letters come from a font twice as large, which holds only the letters that titles use. To use others, add the
 * title to CURVED_TITLES in main/ui/fonts/make_fonts.py and run: python main/ui/fonts/make_fonts.py 56
 * tools/ui_check fails when a letter is missing. The device then shows the title straight.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char * text;            /* Not copied, so use a constant */
    lv_style_t * style;           /* The text style in ui_theme.h with this size. Its colour is used, also after a theme change */
    float size;                   /* The font size in Figma */
    float x, y, width, height;    /* The text-path layer in Figma. The text is centred on the top of the ellipse that fills it */
} ui_curved_title_t;

/* Draws the title once, into about 6 KB of PSRAM that is freed when the object is deleted. Without that memory, the
 * title is straight. */
lv_obj_t * ui_CurvedTitle_create(lv_obj_t * parent, const ui_curved_title_t * title);

#ifdef UI_SIM
/* For tests */
extern bool ui_CurvedTitle_no_memory;  /* Pretend that there is none */
extern int ui_CurvedTitle_drawings;    /* How many are in memory */
#endif

#ifdef __cplusplus
}
#endif
