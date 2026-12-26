#include "../ui.h"

#define TOO_EARLY_MS 500  /* A tap this soon after it appeared was meant for what was there before */

#define LEVEL_WIDTH     116  /* The inside of the battery, when full */
#define LEVEL_NARROWEST 4    /* So that an empty battery still shows some */

/* What the screen shows. As in Figma until ui_LowBatteryScreen_open changes it */
static int s_percent = 10;
static bool s_shutting_down;
static void (*s_closed)(void);
static uint32_t s_opened;

static void dismiss(void)
{
    if(s_shutting_down || lv_tick_elaps(s_opened) < TOO_EARLY_MS) return;
    void (*closed)(void) = s_closed;
    s_closed = NULL;
    ui_close_message();
    if(closed) closed();
}

static void on_click(lv_event_t * e)
{
    LV_UNUSED(e);
    dismiss();
}

static bool swipe(lv_dir_t direction)
{
    if(direction == LV_DIR_TOP || direction == LV_DIR_RIGHT) dismiss();
    return true;
}

static lv_obj_t * add_shape(lv_obj_t * screen, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height,
                            lv_coord_t radius)
{
    lv_obj_t * shape = lv_obj_create(screen);
    lv_obj_remove_style_all(shape);
    lv_obj_clear_flag(shape, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);  /* So that a tap on it reaches the screen */
    lv_obj_set_pos(shape, x, y);
    lv_obj_set_size(shape, width, height);
    lv_obj_set_style_radius(shape, radius, 0);
    return shape;
}

static void fill(lv_obj_t * shape, lv_color_t color)
{
    lv_obj_set_style_bg_color(shape, color, 0);
    lv_obj_set_style_bg_opa(shape, LV_OPA_COVER, 0);
}

static lv_obj_t * add_text(lv_obj_t * screen, lv_style_t * style, lv_coord_t x, lv_coord_t y, lv_coord_t width,
                           lv_coord_t height)
{
    lv_obj_t * label = lv_label_create(screen);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    return label;
}

static void create(lv_obj_t * screen)
{
    s_opened = lv_tick_get();
    UI_NAME(screen, "Background");
    lv_obj_add_event_cb(screen, on_click, LV_EVENT_CLICKED, NULL);

    /* Figma 58713:257, 58713:266 */
    lv_obj_t * title = add_text(screen, &ui_style_text_title, 60, 48, 240, 34);
    lv_label_set_text_static(title, s_shutting_down ? "Good night" : "Low battery");
    UI_NAME(title, "Title");

    /* Figma 58713:258, 58713:267 */
    lv_obj_t * mascot = lv_img_create(screen);
    lv_img_set_src(mascot, s_shutting_down ? &ui_img_mascot5 : &ui_img_mascot4);
    lv_obj_set_pos(mascot, s_shutting_down ? 36 : 56, s_shutting_down ? 106 : 104);
    UI_NAME(mascot, "Mascot");

    /* Figma 58713:259, 58713:260, 58713:261 */
    lv_obj_t * outline = add_shape(screen, 164, 98, 134, 66, 16);
    lv_obj_set_style_border_color(outline, ui_colors.text_blue, 0);
    lv_obj_set_style_border_width(outline, 5, 0);
    UI_NAME(outline, "BatteryOutline");
    lv_obj_t * tip = add_shape(screen, 301, 118, 7, 26, 3);
    fill(tip, ui_colors.text_blue);
    UI_NAME(tip, "BatteryTip");
    lv_obj_t * level = add_shape(screen, 173, 107, LV_MAX((s_percent * LEVEL_WIDTH + 50) / 100, LEVEL_NARROWEST), 48, 4);
    fill(level, lv_color_hex(0xff383c));
    UI_NAME(level, "BatteryLevel");

    /* Figma 58713:262, 58713:272 */
    lv_obj_t * percent = add_text(screen, &ui_style_text_digits, 164, 168, 134, 46);
    lv_label_set_text_fmt(percent, "%d%%", s_percent);
    UI_NAME(percent, "BatteryPercent");

    /* Figma 58713:263, 58713:273 */
    lv_obj_t * message = add_text(screen, &ui_style_text_body, 40, 224, 280, 54);
    lv_label_set_text_static(message, s_shutting_down ? "My battery is empty.\nI am turning off now."
                                                      : "Please charge me soon,\nor I will fall asleep.");
    UI_NAME(message, "Message");
}

bool ui_LowBatteryScreen_open(int percent, bool shutting_down, void (*closed)(void))
{
    if(!shutting_down && ui_is_open(&ui_MessageDialog)) return false;
    ui_close_message();  /* A message when shutting down, or an older warning */
    s_percent = LV_CLAMP(0, percent, 100);
    s_shutting_down = shutting_down;
    s_closed = closed;
    ui_open(&ui_LowBatteryScreen);
    return true;
}

const ui_screen_t ui_LowBatteryScreen = {
    .name = "LowBatteryScreen",
    .create = create,
    .swipe = swipe,
    .message = true,
};
