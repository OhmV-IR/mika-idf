#include "../ui.h"

#include <math.h>

#define PANEL_Y     214
#define RING_SIZE   52
#define PICK_RADIUS 170  /* How far from the middle, and how far down, the ring goes. Its edge may leave the round glass, */
#define PICK_BOTTOM 200  /* but must not cover the question on the panel */
#define SAMPLE      2    /* px on each side. An average, because the gradient mixes pixels to hide its steps */
#define DAYS        7

/* Valid only while the screen is open */
static lv_obj_t * s_screen;
#if CONFIG_MIKA_COLOURS_EARNED
static bool s_unlocked;
static lv_obj_t * s_dots[DAYS];  /* Only while locked */
#endif
static lv_obj_t * s_panel;       /* Only while unlocked, as is the next */
static lv_obj_t * s_panel_background;

/* Only while choosing */
static lv_obj_t * s_ring;        /* NULL while not */
static lv_obj_t * s_hint;
static lv_obj_t * s_cancel;
static lv_obj_t * s_keep;
static lv_obj_t * s_original;
static int s_hue;

static lv_obj_t * add_plain(lv_obj_t * parent, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, height);
    return obj;
}

static lv_obj_t * add_circle(lv_obj_t * parent, lv_coord_t x, lv_coord_t y, lv_coord_t size, lv_color_t color)
{
    lv_obj_t * circle = add_plain(parent, x, y, size, size);
    lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(circle, color, 0);
    lv_obj_set_style_bg_opa(circle, LV_OPA_COVER, 0);
    return circle;
}

static lv_obj_t * add_text(lv_obj_t * parent, lv_style_t * style, const char * text, lv_coord_t x, lv_coord_t y,
                           lv_coord_t width)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(label, text);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_width(label, width);
    return label;
}

/* Its label is its only child */
static lv_obj_t * add_button(lv_obj_t * parent, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height,
                             const char * text, lv_event_cb_t clicked)
{
    lv_obj_t * button = add_plain(parent, x, y, width, height);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
    add_text(button, &ui_style_text_key, text, 0, (lv_coord_t)((height - ui_font_mogra_20.line_height) / 2), width);
    return button;
}

/* A main button is dark with pale text, and another one pale with black text */
static void color_button(lv_obj_t * button, const ui_colors_t * colors, bool main)
{
    lv_obj_set_style_bg_color(button, main ? colors->text_blue : colors->accent_soft, 0);
    lv_obj_set_style_bg_color(button, colors->accent, LV_STATE_PRESSED);
    lv_obj_set_style_text_color(lv_obj_get_child(button, 0), main ? colors->background : colors->text, 0);
}

/* ---- Until it is unlocked ---- */
#if CONFIG_MIKA_COLOURS_EARNED

static void on_to_do(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_ToDoScreen);
}

static void show_days(int days)
{
    for(int i = 0; i < DAYS; i++) {
        lv_obj_set_style_bg_color(s_dots[i], i < days ? ui_colors.text_blue : ui_colors.accent_soft, 0);
    }
}

static void create_locked(int days)
{
    UI_NAME(s_screen, "Background");

    /* Figma 58776:1039 */
    lv_obj_t * title = add_text(s_screen, &ui_style_text_title, "Colours", 60, 15, 240);
    UI_NAME(title, "Title");

    /* Figma 58776:1040, 58776:1041 and 58776:1042 */
    lv_obj_t * preview = lv_img_create(s_screen);
    lv_img_set_src(preview, &ui_img_color_preview);
    lv_obj_set_pos(preview, 138, 54);
    UI_NAME(preview, "ColorPreview");
    lv_obj_t * circle = add_circle(s_screen, 160, 76, 40, ui_colors.background);
    UI_NAME(circle, "LockCircle");
    lv_obj_t * lock = lv_img_create(s_screen);
    lv_img_set_src(lock, &ui_img_color_lock);
    lv_obj_set_pos(lock, 169, 85);
    lv_obj_set_style_img_recolor(lock, ui_colors.text_blue, 0);
    lv_obj_set_style_img_recolor_opa(lock, LV_OPA_COVER, 0);
    UI_NAME(lock, "LockIcon");

    /* Figma 58776:1044 */
    lv_obj_t * message = add_text(s_screen, &ui_style_text_body,
                                  "Finish your to-do list\n7 days in a row, and I\nlet you pick my colours.", 30, 146, 300);
    UI_NAME(message, "Message");

    /* Figma 58776:1045 to 58776:1051 */
    static const char * const NAMES[DAYS] = {
        "Day1Dot", "Day2Dot", "Day3Dot", "Day4Dot", "Day5Dot", "Day6Dot", "Day7Dot",
    };
    for(int i = 0; i < DAYS; i++) {
        s_dots[i] = add_circle(s_screen, (lv_coord_t)(107 + 22 * i), 236, 14, ui_colors.accent_soft);
        UI_NAME(s_dots[i], NAMES[i]);
    }
    show_days(days);

    /* Figma 58776:1052 */
    lv_obj_t * button = add_button(s_screen, 105, 264, 150, 48, "To-do list", on_to_do);
    color_button(button, &ui_colors, true);
    UI_NAME(button, "ToDoButton");
    UI_NAME(lv_obj_get_child(button, 0), "ToDoLabel");

    LV_UNUSED(NAMES);  /* These are only named in the PC build */
    LV_UNUSED(title);
    LV_UNUSED(circle);
    LV_UNUSED(message);
}
#endif

/* ---- The panel ---- */
static void show_opened(void);

static void on_close(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_back();
}

static void on_cancel(lv_event_t * e)
{
    LV_UNUSED(e);
    show_opened();
}

static void keep(int hue)
{
    ui_theme_set(hue);  /* Before going back, which creates the next screen */
    ui_event_set_theme(hue);
    ui_back();
    if(ui_is_open(&ui_ColorPickerScreen)) show_opened();  /* It was the first screen */
}

static void on_keep(lv_event_t * e)
{
    LV_UNUSED(e);
    keep(s_hue);
}

static void on_original(lv_event_t * e)
{
    LV_UNUSED(e);
    keep(UI_THEME_ORIGINAL);
}

/* Figma 58776:1020 and 58776:1021. Empty, in the colours that the device has */
static void clear_panel(void)
{
    if(s_ring) lv_obj_del(s_ring);
    s_ring = NULL;
    lv_obj_clean(s_panel);
    s_panel_background = add_plain(s_panel, 0, PANEL_Y, LV_HOR_RES, (lv_coord_t)(LV_VER_RES - PANEL_Y));
    lv_obj_add_flag(s_panel_background, LV_OBJ_FLAG_CLICKABLE);  /* Or a touch would reach the gradient below it */
    lv_obj_set_style_bg_color(s_panel_background, ui_colors.background, 0);
    lv_obj_set_style_bg_opa(s_panel_background, LV_OPA_COVER, 0);
    UI_NAME(s_panel_background, "PanelBackground");
}

static void show_opened(void)
{
    clear_panel();

    /* Figma 58776:1022 and 58776:1023 */
    lv_obj_t * hint = add_text(s_panel, &ui_style_text_body, "Drag to pick\na colour", 60, 226, 240);
    UI_NAME(hint, "Hint");
    lv_obj_t * close = add_button(s_panel, 119, 288, 122, 44, "Close", on_close);
    color_button(close, &ui_colors, false);
    UI_NAME(close, "CloseButton");
    UI_NAME(lv_obj_get_child(close, 0), "CloseLabel");
    LV_UNUSED(hint);
}

static void show_choosing(void)
{
    clear_panel();

    /* Figma 58776:1029 to 58776:1035 */
    s_hint = add_text(s_panel, &ui_style_text_body, "Like this?", 60, 224, 240);
    UI_NAME(s_hint, "Hint");
    s_cancel = add_button(s_panel, 62, 258, 114, 44, "Cancel", on_cancel);
    UI_NAME(s_cancel, "CancelButton");
    UI_NAME(lv_obj_get_child(s_cancel, 0), "CancelLabel");
    s_keep = add_button(s_panel, 184, 258, 114, 44, "Keep it", on_keep);
    UI_NAME(s_keep, "KeepButton");
    UI_NAME(lv_obj_get_child(s_keep, 0), "KeepLabel");
    s_original = add_button(s_panel, 112, 310, 136, 30, "Back to original", on_original);
    lv_obj_set_ext_click_area(s_original, 4);
    lv_obj_t * label = lv_obj_get_child(s_original, 0);
    lv_obj_set_style_text_font(label, &ui_font_mogra_15, 0);
    lv_obj_set_y(label, 6);
    UI_NAME(s_original, "OriginalButton");
    UI_NAME(label, "OriginalLabel");

    /* Figma 58776:1036 */
    s_ring = add_circle(s_screen, 0, 0, RING_SIZE, ui_colors.background);
    lv_obj_set_style_border_width(s_ring, 5, 0);
    lv_obj_set_style_border_color(s_ring, lv_color_white(), 0);
    UI_NAME(s_ring, "PickRing");
}

/* ---- Choosing ---- */

/* The hue of the gradient around this pixel, from 0 to 359. Of a pure grey, which has none, the one from before */
static int hue_at(lv_coord_t x, lv_coord_t y, int before)
{
    const lv_img_dsc_t * image = &ui_img_color_gradient;
    const lv_color_t * pixels = (const lv_color_t *)image->data;
    const int width = image->header.w, height = image->header.h;
    int red_sum = 0, green_sum = 0, blue_sum = 0, count = 0;
    for(int row = LV_MAX(y - SAMPLE, 0); row <= LV_MIN(y + SAMPLE, height - 1); row++) {
        for(int column = LV_MAX(x - SAMPLE, 0); column <= LV_MIN(x + SAMPLE, width - 1); column++, count++) {
            const lv_color_t pixel = pixels[row * width + column];
            red_sum += LV_COLOR_GET_R(pixel);
            green_sum += LV_COLOR_GET_G(pixel);
            blue_sum += LV_COLOR_GET_B(pixel);
        }
    }
    const float red = (float)red_sum / (float)(31 * count), green = (float)green_sum / (float)(63 * count),
                blue = (float)blue_sum / (float)(31 * count);
    const float most = fmaxf(red, fmaxf(green, blue)), range = most - fminf(red, fminf(green, blue));
    if(range < 0.001f) return before;

    const float sixth = most == red ? (green - blue) / range : most == green ? 2 + (blue - red) / range
                                                                            : 4 + (red - green) / range;
    return ((int)lroundf(sixth * 60) + 360) % 360;
}

/* Puts the ring at the finger, or as near to it as it goes, and shows the colours of what is there */
static void pick(lv_coord_t x, lv_coord_t y)
{
    const bool first = s_ring == NULL;
    if(first) show_choosing();

    const lv_coord_t middle_x = LV_HOR_RES / 2, middle_y = LV_VER_RES / 2;
    const float across = (float)(x - middle_x), down = (float)(LV_MIN(y, PICK_BOTTOM) - middle_y);
    const float part = fminf(1, PICK_RADIUS / fmaxf(hypotf(across, down), 1));
    x = (lv_coord_t)(middle_x + lroundf(across * part));
    y = (lv_coord_t)(middle_y + lroundf(down * part));
    lv_obj_set_pos(s_ring, x - RING_SIZE / 2, y - RING_SIZE / 2);

    const int hue = hue_at(x, y, s_hue);
    if(hue == s_hue && !first) return;
    s_hue = hue;
    ui_colors_t colors;
    ui_theme_colors(hue, &colors);
    lv_obj_set_style_bg_color(s_ring, lv_color_hsv_to_rgb((uint16_t)hue, 58, 78), 0);
    lv_obj_set_style_bg_color(s_panel_background, colors.background, 0);
    lv_obj_set_style_text_color(s_hint, colors.text_blue, 0);
    color_button(s_cancel, &colors, false);
    color_button(s_keep, &colors, true);
    color_button(s_original, &colors, false);
}

static void on_gradient(lv_event_t * e)
{
    LV_UNUSED(e);
    lv_point_t finger;
    lv_indev_get_point(lv_indev_get_act(), &finger);
    pick(finger.x, finger.y);
}

static void create_unlocked(void)
{
    s_ring = NULL;
    s_hue = 0;

    /* Figma 58776:1019. The panel hides the rest of the picture, so that is not stored */
    lv_obj_t * gradient = add_plain(s_screen, 0, 0, LV_HOR_RES, LV_VER_RES);
    lv_obj_add_flag(gradient, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(gradient, LV_OBJ_FLAG_GESTURE_BUBBLE);  /* A drag is not a swipe */
    lv_obj_add_event_cb(gradient, on_gradient, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(gradient, on_gradient, LV_EVENT_PRESSING, NULL);
    UI_NAME(gradient, "ColorGradient");
    lv_obj_t * picture = lv_img_create(gradient);
    lv_img_set_src(picture, &ui_img_color_gradient);

    s_panel = add_plain(s_screen, 0, 0, LV_HOR_RES, LV_VER_RES);
    UI_NAME(s_panel, "Panel");
    show_opened();
}

/* ---- The screen ---- */

static void create(lv_obj_t * screen)
{
    s_screen = screen;
#if CONFIG_MIKA_COLOURS_EARNED
    int days = 0;
    s_unlocked = ui_event_colours_unlocked(&days);
    if(!s_unlocked) {
        create_locked(days);
        return;
    }
#endif
    create_unlocked();
}

#if CONFIG_MIKA_COLOURS_EARNED
void ui_ColorPickerScreen_refresh(void)
{
    if(!ui_is_open(&ui_ColorPickerScreen)) return;
    int days = 0;
    if(ui_event_colours_unlocked(&days) != s_unlocked) {
        lv_obj_clean(s_screen);
        create(s_screen);
        ui_ignore_touch();
    }
    else if(!s_unlocked) show_days(days);
}
#endif

const ui_screen_t ui_ColorPickerScreen = {
    .name = "ColorPickerScreen",
    .create = create,
};
