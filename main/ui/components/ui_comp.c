#include "ui_comp.h"

#include "../ui_theme.h"

lv_obj_t * ui_add_text(lv_obj_t * parent, lv_style_t * style, const char * text,
                       lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_add_flag(box, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, width, height);
    lv_obj_t * label = lv_label_create(box);
    lv_obj_add_style(label, style, 0);
    lv_label_set_text(label, text);
    return label;
}

void ui_format_time(char * text, size_t size, int hour, int minute, bool hour_24)
{
    if(hour_24) lv_snprintf(text, size, "%d:%02d", hour, minute);
    else lv_snprintf(text, size, "%d:%02d %s", hour % 12 ? hour % 12 : 12, minute, hour < 12 ? "AM" : "PM");
}

void ui_format_duration(char * text, size_t size, uint32_t seconds)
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

void ui_add_message(lv_obj_t * screen, const char * text, lv_coord_t y)
{
    lv_obj_t * message = lv_label_create(screen);
    lv_obj_add_style(message, &ui_style_text_body, 0);
    lv_obj_set_style_text_align(message, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(message, text);
    lv_obj_set_pos(message, 40, y);
    lv_obj_set_width(message, 280);
    UI_NAME(message, "Message");
}

bool ui_is_touched(void)
{
    for(lv_indev_t * indev = lv_indev_get_next(NULL); indev; indev = lv_indev_get_next(indev)) {
        if(indev->proc.state == LV_INDEV_STATE_PRESSED) return true;
    }
    return false;
}

lv_obj_t * ui_add_line(lv_obj_t * parent, lv_style_t * style, const lv_font_t * font, lv_coord_t x, lv_coord_t y,
                       lv_coord_t width)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, font->line_height);
    return label;
}

lv_obj_t * ui_add_button(lv_obj_t * parent, const char * text, lv_coord_t x, lv_coord_t y, lv_coord_t width, bool main,
                         lv_event_cb_t clicked)
{
    lv_obj_t * button = lv_obj_create(parent);
    lv_obj_remove_style_all(button);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(button, main ? ui_colors.text_blue : ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, width, 48);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t * label = lv_label_create(button);
    lv_obj_add_style(label, &ui_style_text_key, 0);
    if(main) lv_obj_set_style_text_color(label, ui_colors.background, 0);
    lv_label_set_text_static(label, text);
    lv_obj_center(label);
    return button;
}

void ui_add_main_button(lv_obj_t * screen, const char * text, lv_coord_t y, lv_event_cb_t clicked)
{
    lv_obj_t * button = ui_add_button(screen, text, 105, y, 150, true, clicked);
    UI_NAME(button, "MainButton");
    UI_NAME(lv_obj_get_child(button, 0), "MainLabel");
    LV_UNUSED(button);
}
