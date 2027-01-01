#include "../ui.h"

#include <string.h>

#define LINE_X      74  /* Of the next event */
#define LINE_WIDTH  195

typedef struct {
    lv_obj_t * time;
#if CONFIG_MIKA_CALENDAR
    lv_obj_t * line, * when, * name;  /* The next event. NULL without one */
    char shown[96];                   /* Its whole name. The label can end in dots */
#endif
} clock_face_t;

static clock_face_t s_clock;        /* On ClockScreen. Valid only while it is open */
#if CONFIG_MIKA_SCREENSAVER
static clock_face_t s_screensaver;  /* The same on the screensaver, which can cover ClockScreen itself */
#endif
static bool s_24_hour;

static lv_obj_t * add_mascot(lv_obj_t * screen, const lv_img_dsc_t * image, int x, int y)
{
    lv_obj_t * mascot = lv_img_create(screen);
    lv_img_set_src(mascot, image);
    lv_obj_set_pos(mascot, x, y);
    return mascot;
}

#if CONFIG_MIKA_CALENDAR
/* Figma 58799:1405: the time in blue and the name in black, together in the middle */
static void add_line(clock_face_t * clock)
{
    clock->line = lv_obj_create(lv_obj_get_parent(clock->time));
    lv_obj_remove_style_all(clock->line);
    lv_obj_clear_flag(clock->line, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(clock->line, LINE_X, 69);
    lv_obj_set_size(clock->line, LINE_WIDTH, 21);
    UI_NAME(clock->line, "NextEvent");

    clock->when = lv_label_create(clock->line);
    lv_obj_add_style(clock->when, &ui_style_text_label, 0);
    lv_label_set_text_static(clock->when, "");
    clock->name = lv_label_create(clock->line);
    lv_obj_add_style(clock->name, &ui_style_text_label, 0);
    lv_obj_add_style(clock->name, &ui_style_text_black, 0);
    lv_label_set_long_mode(clock->name, LV_LABEL_LONG_DOT);
    lv_label_set_text_static(clock->name, "");
    clock->shown[0] = '\0';
}
#endif

static void add_clock(lv_obj_t * screen, clock_face_t * clock)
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
    clock->time = time;
#if CONFIG_MIKA_CALENDAR
    clock->line = NULL;
#endif
}

static void create(lv_obj_t * screen)
{
    add_clock(screen, &s_clock);
}

#if CONFIG_MIKA_SCREENSAVER
static void create_screensaver(lv_obj_t * screen)
{
    add_clock(screen, &s_screensaver);
}
#endif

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
    if(ui_is_open(&ui_ClockScreen)) show_time(s_clock.time, text);
#if CONFIG_MIKA_SCREENSAVER
    if(ui_is_open(&ui_Screensaver)) show_time(s_screensaver.time, text);
#endif
}

#if CONFIG_MIKA_CALENDAR
static lv_coord_t width_of(const char * text)
{
    return lv_txt_get_width(text, (uint32_t)strlen(text), &ui_font_mogra_17, 0, LV_TEXT_FLAG_NONE);
}

/* The name gets the room that the time leaves. This is called every second, so it only draws what is new */
static void show_event(clock_face_t * clock, const char * when, const char * name)
{
    if(name == NULL) {
        if(clock->line) lv_obj_del(clock->line);
        clock->line = NULL;
        return;
    }
    if(clock->line == NULL) add_line(clock);
    if(strcmp(when, lv_label_get_text(clock->when)) == 0 && strcmp(name, clock->shown) == 0) return;
    lv_snprintf(clock->shown, sizeof(clock->shown), "%s", name);

    const lv_coord_t gap = width_of("  ");
    const lv_coord_t when_width = width_of(when);
    const lv_coord_t name_width = LV_MIN(width_of(name), LINE_WIDTH - when_width - gap);
    const lv_coord_t left = (lv_coord_t)((LINE_WIDTH - when_width - gap - name_width) / 2);
    lv_label_set_text(clock->when, when);
    lv_obj_set_pos(clock->when, left, 0);
    lv_label_set_text(clock->name, name);
    lv_obj_set_pos(clock->name, (lv_coord_t)(left + when_width + gap), 0);
    lv_obj_set_size(clock->name, name_width, ui_font_mogra_17.line_height);
}

void ui_ClockScreen_set_event(const ui_calendar_t * calendar)
{
    char when[16] = "";
    const char * name = calendar->name;
    if(calendar->state != UI_CALENDAR_READY || calendar->show == UI_EVENT_NOTHING_TODAY) name = NULL;
    else if(calendar->show == UI_EVENT_NEXT) {
        ui_format_time(when, sizeof(when), calendar->start.hour, calendar->start.minute, calendar->hour_24);
    }
    else lv_snprintf(when, sizeof(when), "%s", calendar->show == UI_EVENT_NOW ? "Now" : "All day");
    if(ui_is_open(&ui_ClockScreen)) show_event(&s_clock, when, name);
#if CONFIG_MIKA_SCREENSAVER
    if(ui_is_open(&ui_Screensaver)) show_event(&s_screensaver, when, name);
#endif
}
#endif

const ui_screen_t ui_ClockScreen = {
    .name = "ClockScreen",
    .create = create,
};

#if CONFIG_MIKA_SCREENSAVER
const ui_screen_t ui_Screensaver = {
    .name = "Screensaver",
    .create = create_screensaver,
    .screensaver = true,
};
#endif
