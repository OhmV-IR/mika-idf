#include "../ui.h"

#define TOO_EARLY_MS 500  /* A tap this soon after it appeared or changed was meant for what was there before */

/* What it shows. As in Figma until ui_RingingScreen_show says something else */
static ui_ringing_t s_ringing = {.alarm = true, .hour = 6, .minute = 30, .timer_seconds = 600};
static uint32_t s_opened;

static void on_snooze(lv_event_t * e)
{
    LV_UNUSED(e);
    if(lv_tick_elaps(s_opened) >= TOO_EARLY_MS) ui_event_ringing_snooze();
}

static void on_stop(lv_event_t * e)
{
    LV_UNUSED(e);
    if(lv_tick_elaps(s_opened) >= TOO_EARLY_MS) ui_event_ringing_stop();
}

static lv_obj_t * add_text(lv_obj_t * parent, lv_style_t * style, lv_coord_t x, lv_coord_t y, lv_coord_t width,
                           lv_coord_t height)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    return label;
}

/* A pill that is as round as it is high */
static lv_obj_t * add_button(lv_obj_t * screen, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height,
                             lv_color_t color, lv_color_t pressed, lv_event_cb_t clicked)
{
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_remove_style_all(button);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, height);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(button, color, 0);
    lv_obj_set_style_bg_color(button, pressed, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
    return button;
}

static void add_mascot(lv_obj_t * screen, const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * mascot = lv_img_create(screen);
    lv_img_set_src(mascot, image);
    lv_obj_set_pos(mascot, x, y);
    UI_NAME(mascot, "Mascot");
}

/* Such as "10 min", "1 h 30 min" or "45 s" */
static void format_duration(char * text, size_t size, uint32_t seconds)
{
    static const char * const UNITS[] = {"h", "min", "s"};
    const int parts[] = {(int)(seconds / 3600), (int)(seconds / 60 % 60), (int)(seconds % 60)};
    size_t length = 0;
    text[0] = '\0';
    for(int i = 0; i < 3; i++) {
        if(parts[i] == 0 || length >= size) continue;
        length += (size_t)lv_snprintf(text + length, size - length, "%s%d %s", length ? " " : "", parts[i], UNITS[i]);
    }
}

/* Also for an alarm and the timer together: the two buttons do the right thing for both */
static void add_alarm(lv_obj_t * screen)
{
    /* Figma 58760:816, 58760:817 */
    lv_obj_t * title = add_text(screen, &ui_style_text_body, 60, 22, 240, 27);
    lv_label_set_text_static(title, s_ringing.timer ? "Alarm and timer" : "Alarm");
    UI_NAME(title, "Title");

    lv_obj_t * time = add_text(screen, &ui_style_text_time, 40, 53, 280, 49);
    if(s_ringing.hour_24) {
        lv_label_set_text_fmt(time, "%d:%02d", s_ringing.hour, s_ringing.minute);
    }
    else {
        lv_label_set_text_fmt(time, "%d:%02d %s", s_ringing.hour % 12 ? s_ringing.hour % 12 : 12, s_ringing.minute,
                              s_ringing.hour < 12 ? "AM" : "PM");
    }
    UI_NAME(time, "Time");

    /* Figma 58760:818, 58760:819 */
    lv_obj_t * snooze = add_button(screen, 48, 112, 264, 96, ui_colors.text_blue, ui_colors.accent, on_snooze);
    UI_NAME(snooze, "SnoozeButton");
    lv_obj_t * snooze_label = add_text(snooze, &ui_style_text_instruction, 0, 28, 264, 41);
    lv_obj_set_style_text_color(snooze_label, ui_colors.background, 0);
    lv_label_set_text_static(snooze_label, "Snooze");
    UI_NAME(snooze_label, "SnoozeLabel");

    /* Figma 58760:820, 58760:821 */
    lv_obj_t * stop = add_button(screen, 70, 222, 220, 72, ui_colors.accent_soft, ui_colors.accent, on_stop);
    UI_NAME(stop, "StopButton");
    lv_obj_t * stop_label = add_text(stop, &ui_style_text_title, 0, 19, 220, 34);
    lv_obj_add_style(stop_label, &ui_style_text_black, 0);
    lv_label_set_text_static(stop_label, "Stop");
    UI_NAME(stop_label, "StopLabel");

    /* Figma 58760:822 */
    add_mascot(screen, &ui_img_mascot_alarm, 160, 302);
}

static void add_timer(lv_obj_t * screen)
{
    /* Figma 58760:825, 58760:826, 58760:827 */
    lv_obj_t * title = add_text(screen, &ui_style_text_body, 60, 26, 240, 27);
    lv_label_set_text_static(title, "Timer");
    UI_NAME(title, "Title");

    lv_obj_t * message = add_text(screen, &ui_style_text_digits, 40, 66, 280, 48);
    lv_label_set_text_static(message, "Time's up");
    UI_NAME(message, "Message");

    char text[24];
    format_duration(text, sizeof(text), s_ringing.timer_seconds);
    lv_obj_t * duration = add_text(screen, &ui_style_text_body, 60, 116, 240, 27);
    lv_label_set_text(duration, text);
    UI_NAME(duration, "Duration");

    /* Figma 58760:828, 58760:829 */
    lv_obj_t * stop = add_button(screen, 48, 160, 264, 112, ui_colors.text_blue, ui_colors.accent, on_stop);
    UI_NAME(stop, "StopButton");
    lv_obj_t * stop_label = add_text(stop, &ui_style_text_digits, 0, 33, 264, 46);
    lv_obj_set_style_text_color(stop_label, ui_colors.background, 0);
    lv_label_set_text_static(stop_label, "Stop");
    UI_NAME(stop_label, "StopLabel");

    /* Figma 58760:830. The same picture as on the settings screens */
    add_mascot(screen, &ui_img_mascot_settings, 158, 288);
}

static void create(lv_obj_t * screen)
{
    s_opened = lv_tick_get();
    UI_NAME(screen, "Background");
    if(s_ringing.alarm) add_alarm(screen);
    else add_timer(screen);
}

void ui_RingingScreen_show(const ui_ringing_t * ringing)
{
    ui_close_ringing();  /* Made again, so that a finger which was there presses nothing */
    if(!ringing->alarm && !ringing->timer) return;
    s_ringing = *ringing;
    ui_open(&ui_RingingScreen);
}

const ui_screen_t ui_RingingScreen = {
    .name = "RingingScreen",
    .create = create,
    .ringing = true,
};
