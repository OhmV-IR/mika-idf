#include "../ui.h"

#include <string.h>

static lv_obj_t * s_time;              /* On ClockScreen. Valid only while it is open */
static lv_obj_t * s_screensaver_time;  /* The same on the screensaver, which can cover ClockScreen itself */
static bool s_24_hour;

static lv_obj_t * add_mascot(lv_obj_t * screen, const lv_img_dsc_t * image, int x, int y)
{
    lv_obj_t * mascot = lv_img_create(screen);
    lv_img_set_src(mascot, image);
    lv_obj_set_pos(mascot, x, y);
    return mascot;
}

/* Returns the label with the time */
static lv_obj_t * add_clock(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 36:893 */
    lv_obj_t * time = lv_label_create(screen);
    lv_obj_add_style(time, &ui_style_text_time, 0);
    lv_obj_set_style_text_letter_space(time, 2, 0);
    lv_label_set_text(time, "--:--");  /* Until the device knows the time */
    lv_obj_set_pos(time, 136, 27);
    lv_obj_set_size(time, 170, 50);
    UI_NAME(time, "Time");

    /* Figma 58699:240, 58699:241, 83:303, 82:298, 58699:242 */
    lv_obj_t * mascots[] = {
        add_mascot(screen, &ui_img_mascot1, 145, 60),
        add_mascot(screen, &ui_img_mascot2, 11, 75),
        add_mascot(screen, &ui_img_mascot3, 82, 163),
        add_mascot(screen, &ui_img_mascot4, 261, 142),
        add_mascot(screen, &ui_img_mascot5, 162, 259),
    };
    UI_NAME(mascots[0], "Mascot1");
    UI_NAME(mascots[1], "Mascot2");
    UI_NAME(mascots[2], "Mascot3");
    UI_NAME(mascots[3], "Mascot4");
    UI_NAME(mascots[4], "Mascot5");
    LV_UNUSED(mascots);
    return time;
}

static void create(lv_obj_t * screen)
{
    s_time = add_clock(screen);
}

static void create_screensaver(lv_obj_t * screen)
{
    s_screensaver_time = add_clock(screen);
}

static void show_time(lv_obj_t * label, const char * text)
{
    if(strcmp(text, lv_label_get_text(label)) != 0) lv_label_set_text(label, text);
}

void ui_ClockScreen_set_24_hour(bool on)
{
    s_24_hour = on;
}

void ui_ClockScreen_set_time(int hour, int minute)
{
    char text[16];
    if(!s_24_hour) hour = hour % 12 ? hour % 12 : 12;
    lv_snprintf(text, sizeof(text), "%d:%02d", hour, minute);
    if(ui_is_open(&ui_ClockScreen)) show_time(s_time, text);
    if(ui_is_open(&ui_Screensaver)) show_time(s_screensaver_time, text);
}

const ui_screen_t ui_ClockScreen = {
    .name = "ClockScreen",
    .create = create,
};

const ui_screen_t ui_Screensaver = {
    .name = "Screensaver",
    .create = create_screensaver,
    .screensaver = true,
};
