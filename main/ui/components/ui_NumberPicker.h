/**
 * @file ui_NumberPicker.h
 * A row of numbers that is dragged to the side to choose one. The number in the box is the chosen one. After the last
 * number comes the first again. Minutes, on AlarmMinuteScreen:
 *
 *   ui_NumberPicker_create(screen, &(ui_number_picker_t){
 *       .min = 0, .max = 59, .value = s_minute, .leading_zeros = true,
 *       .x = {37.875f, 93, 152.625f, 219, 292.125f}, .y = 166,
 *       .changed = on_changed, .tapped = on_tapped,
 *   });
 *
 * Numbers of four digits do not fit five in a row. With wide, there are three, as on DateYearScreen.
 *
 * It is as wide as the screen. It keeps every drag that starts on the numbers, or up to 50 px above or below the box.
 * Swipes that start elsewhere still work.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UI_NUMBER_PICKER_SHOWN 5  /* How many numbers there are to see. The middle one is in the box */

typedef struct {
    int min, max;                     /* Both can be chosen. Up to 7 characters each */
    int value;                        /* The number to start with. One outside min and max becomes the nearest of them */
    bool leading_zeros;               /* 05 instead of 5 */
    float x[UI_NUMBER_PICKER_SHOWN];  /* The text layers in Figma, which hold 1 to 5, or 01 to 05 with leading_zeros */
    float y;                          /* Of the first one. The second is 1 px lower in Figma, which the picker does by itself */
    lv_coord_t height;                /* Of the text layers, if they are as wide as their text. 0 for those of the hour
                                       * and minute frames, which are 37 high and have widths of their own */
    bool wide;                        /* For years: three numbers to see, far apart, in a wider box, which starts 1 px
                                       * below the text layers as on DateYearScreen. x is not used */

    /* Optional: another number was chosen. During a drag that is the nearest to the box. When the finger lets go, it is at
     * once the one that the numbers will stop at, so it is right even if the user leaves before they do.
     * Called while the numbers move, so keep it short. */
    void (*changed)(int value);

    /* Optional: the box was tapped. May open another screen. */
    void (*tapped)(int value);
} ui_number_picker_t;

/* Children 0 to 4 of the object are the numbers from left to right when it is created, and the last child is the box.
 * With wide, children 0 and 4 are outside the screen. That is for UI_NAME. */
lv_obj_t * ui_NumberPicker_create(lv_obj_t * parent, const ui_number_picker_t * picker);

#ifdef __cplusplus
}
#endif
