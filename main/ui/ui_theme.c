#include "ui_theme.h"

#include <math.h>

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

static int s_hue;

/* 0xRRGGBB */
static const struct {
    uint32_t background, text, text_blue, icon, track, error, key, keyboard, tick_box;
    uint32_t mood_sad, mood_neutral, mood_happy;
    uint32_t accent, accent_soft, accent_mid, tint;
} ORIGINAL = {
    .background   = 0xD6D5FF,
    .text         = 0x000000,
    .text_blue    = 0x435998,
    .icon         = 0x1D1B20,
    .track        = 0xE8DEF8,
    .error        = 0xFF383C,
    .key          = 0xB8C2FF,
    .keyboard     = 0xD3D5ED,
    .tick_box     = 0x6750A4,
    .mood_sad     = 0xFF383C,
    .mood_neutral = 0xE6F87A,
    .mood_happy   = 0x6DFBA1,
    .accent       = 0x939ED6,
    .accent_soft  = 0xC2C6FA,
    .accent_mid   = 0xAFB8F5,
    .tint         = 0x2550D0,
};

/* ---- The colours of a hue ----
 * Saturation, lightness and opacity are those of the examples in Figma: AppMenuScreen:theme-rose, NowPlayingScreen:
 * theme-mint and MoodPickerScreen:theme-amber */
#define DARK_LIGHTNESS  43    /* %. Of titles and buttons, unless that is too pale to read */
#define MIN_CONTRAST    4.8f  /* With the background. WCAG asks for 4.5, and the display rounds colours */

typedef struct {
    float red, green, blue;   /* 0 to 1 */
} rgb_t;

static float hsl_channel(float hue, float saturation, float lightness, float offset)
{
    const float k = fmodf(offset + hue / 30, 12);
    return lightness - saturation * LV_MIN(lightness, 1 - lightness) * fmaxf(-1, fminf(fminf(k - 3, 9 - k), 1));
}

/* Saturation and lightness from 0 to 1 */
static rgb_t hsl(int hue, float saturation, float lightness)
{
    return (rgb_t){
        hsl_channel((float)hue, saturation, lightness, 0),
        hsl_channel((float)hue, saturation, lightness, 8),
        hsl_channel((float)hue, saturation, lightness, 4),
    };
}

/* What a colour that lets some of another through looks like */
static rgb_t over(rgb_t color, float opacity, rgb_t below)
{
    return (rgb_t){
        color.red * opacity + below.red * (1 - opacity),
        color.green * opacity + below.green * (1 - opacity),
        color.blue * opacity + below.blue * (1 - opacity),
    };
}

static lv_color_t to_lv(rgb_t color)
{
    return lv_color_make((uint8_t)(color.red * 255 + 0.5f), (uint8_t)(color.green * 255 + 0.5f),
                         (uint8_t)(color.blue * 255 + 0.5f));
}

static float linear(float channel)
{
    return channel <= 0.04045f ? channel / 12.92f : powf((channel + 0.055f) / 1.055f, 2.4f);
}

/* As WCAG defines it: https://www.w3.org/TR/WCAG22/#dfn-relative-luminance */
static float luminance(rgb_t color)
{
    return 0.2126f * linear(color.red) + 0.7152f * linear(color.green) + 0.0722f * linear(color.blue);
}

void ui_theme_colors(int hue, ui_colors_t * colors)
{
    *colors = (ui_colors_t){
        .background   = lv_color_hex(ORIGINAL.background),
        .text         = lv_color_hex(ORIGINAL.text),
        .text_blue    = lv_color_hex(ORIGINAL.text_blue),
        .icon         = lv_color_hex(ORIGINAL.icon),
        .track        = lv_color_hex(ORIGINAL.track),
        .error        = lv_color_hex(ORIGINAL.error),
        .key          = lv_color_hex(ORIGINAL.key),
        .keyboard     = lv_color_hex(ORIGINAL.keyboard),
        .tick_box     = lv_color_hex(ORIGINAL.tick_box),
        .mood_sad     = lv_color_hex(ORIGINAL.mood_sad),
        .mood_neutral = lv_color_hex(ORIGINAL.mood_neutral),
        .mood_happy   = lv_color_hex(ORIGINAL.mood_happy),
        .accent       = lv_color_hex(ORIGINAL.accent),
        .accent_soft  = lv_color_hex(ORIGINAL.accent_soft),
        .accent_mid   = lv_color_hex(ORIGINAL.accent_mid),
        .tint         = lv_color_hex(ORIGINAL.tint),
    };
    if(hue == UI_THEME_ORIGINAL) return;

    const rgb_t background = hsl(hue, 1, 0.918f);
    const float brightest = (luminance(background) + 0.05f) / MIN_CONTRAST - 0.05f;
    int lightness = DARK_LIGHTNESS;
    rgb_t dark = hsl(hue, 0.45f, (float)lightness / 100);
    while(luminance(dark) > brightest) dark = hsl(hue, 0.45f, (float)--lightness / 100);

    const rgb_t tint = hsl(hue, 0.7f, 0.48f);
    colors->background  = to_lv(background);
    colors->text_blue   = to_lv(dark);
    colors->tick_box    = to_lv(dark);
    colors->key         = to_lv(hsl(hue, 1, 0.861f));
    colors->keyboard    = to_lv(hsl(hue, 0.42f, 0.878f));
    colors->accent      = to_lv(over(hsl(hue, 0.4f, 0.42f), 0.49f, background));
    colors->accent_soft = to_lv(over(hsl(hue, 0.65f, 0.54f), 0.13f, background));
    colors->accent_mid  = to_lv(over(tint, 0.22f, background));
    colors->tint        = to_lv(tint);
}

static void use_colors(int hue)
{
    s_hue = hue;
    ui_theme_colors(hue, &ui_colors);
    ui_theme_apply();
}

void ui_theme_init(void)
{
    use_colors(UI_THEME_ORIGINAL);
}

void ui_theme_set(int hue)
{
    if(hue != s_hue) use_colors(hue);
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
