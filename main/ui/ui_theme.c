#include "ui_theme.h"

ui_colors_t ui_colors;

lv_style_t ui_style_screen;
lv_style_t ui_style_row;
lv_style_t ui_style_row_pressed;
lv_style_t ui_style_row_marked;
lv_style_t ui_style_row_button;
lv_style_t ui_style_row_button_pressed;
lv_style_t ui_style_text_time;
lv_style_t ui_style_text_digits;
lv_style_t ui_style_text_instruction;
lv_style_t ui_style_text_step;
lv_style_t ui_style_text_title;
lv_style_t ui_style_text_body;
lv_style_t ui_style_text_key;
lv_style_t ui_style_text_label;
lv_style_t ui_style_text_small;
lv_style_t ui_style_text_black;

void ui_theme_init(void)
{
    ui_colors.background   = lv_color_hex(0xD6D5FF);
    ui_colors.text         = lv_color_hex(0x000000);
    ui_colors.text_blue    = lv_color_hex(0x435998);
    ui_colors.icon         = lv_color_hex(0x1D1B20);
    ui_colors.track        = lv_color_hex(0xE8DEF8);
    ui_colors.error        = lv_color_hex(0xFF383C);
    ui_colors.key          = lv_color_hex(0xB8C2FF);
    ui_colors.keyboard     = lv_color_hex(0xD3D5ED);
    ui_colors.mood_sad     = lv_color_hex(0xFF383C);
    ui_colors.mood_neutral = lv_color_hex(0xE6F87A);
    ui_colors.mood_happy   = lv_color_hex(0x6DFBA1);
    ui_colors.accent       = lv_color_hex(0x939ED6);
    ui_colors.accent_soft  = lv_color_hex(0xC2C6FA);
    ui_colors.accent_mid   = lv_color_hex(0xAFB8F5);
    ui_colors.tint         = lv_color_hex(0x2550D0);
    ui_theme_apply();
}

static void text_style(lv_style_t * style, const lv_font_t * font, lv_color_t color)
{
    lv_style_reset(style);
    lv_style_set_text_font(style, font);
    lv_style_set_text_color(style, color);
}

void ui_theme_apply(void)
{
    lv_style_reset(&ui_style_screen);
    lv_style_set_bg_color(&ui_style_screen, ui_colors.background);
    lv_style_set_bg_opa(&ui_style_screen, LV_OPA_COVER);

    lv_style_reset(&ui_style_row);
    lv_style_set_bg_color(&ui_style_row, ui_colors.accent_soft);
    lv_style_set_bg_opa(&ui_style_row, LV_OPA_COVER);
    lv_style_set_radius(&ui_style_row, 28);
    lv_style_set_pad_hor(&ui_style_row, 20);
    lv_style_set_pad_column(&ui_style_row, 10);
    lv_style_set_layout(&ui_style_row, LV_LAYOUT_FLEX);
    lv_style_set_flex_flow(&ui_style_row, LV_FLEX_FLOW_ROW);
    lv_style_set_flex_cross_place(&ui_style_row, LV_FLEX_ALIGN_CENTER);
    lv_style_set_flex_track_place(&ui_style_row, LV_FLEX_ALIGN_CENTER);

    lv_style_reset(&ui_style_row_pressed);
    lv_style_set_bg_color(&ui_style_row_pressed, ui_colors.accent_mid);

    lv_style_reset(&ui_style_row_marked);
    lv_style_set_bg_color(&ui_style_row_marked, ui_colors.text_blue);

    lv_style_reset(&ui_style_row_button);
    lv_style_set_bg_color(&ui_style_row_button, ui_colors.tint);
    lv_style_set_bg_opa(&ui_style_row_button, 0x38);
    lv_style_set_radius(&ui_style_row_button, LV_RADIUS_CIRCLE);
    lv_style_set_bg_img_recolor(&ui_style_row_button, ui_colors.text_blue);
    lv_style_set_bg_img_recolor_opa(&ui_style_row_button, LV_OPA_COVER);

    lv_style_reset(&ui_style_row_button_pressed);
    lv_style_set_bg_opa(&ui_style_row_button_pressed, 0x70);

    text_style(&ui_style_text_time,        &ui_font_mogra_39, ui_colors.text_blue);
    text_style(&ui_style_text_digits,      &ui_font_mogra_38, ui_colors.text_blue);
    text_style(&ui_style_text_instruction, &ui_font_mogra_34, ui_colors.text_blue);
    text_style(&ui_style_text_step,        &ui_font_mogra_30, ui_colors.text_blue);
    text_style(&ui_style_text_title,       &ui_font_mogra_28, ui_colors.text_blue);
    text_style(&ui_style_text_body,        &ui_font_mogra_23, ui_colors.text_blue);
    text_style(&ui_style_text_key,         &ui_font_mogra_20, ui_colors.text);
    text_style(&ui_style_text_label,       &ui_font_mogra_17, ui_colors.text_blue);
    text_style(&ui_style_text_small,       &ui_font_mogra_12, ui_colors.text_blue);

    lv_style_reset(&ui_style_text_black);
    lv_style_set_text_color(&ui_style_text_black, ui_colors.text);

    lv_obj_report_style_change(NULL);
}
