/**
 * Quick settings: the pop-up that a swipe down opens. It has the volume with mute, the brightness and a Wi-Fi shortcut.
 * A swipe up closes it, and so does a tap beside the controls. The space above the two top icons is left free for
 * Bluetooth and charging status.
 */
#include "../ui.h"

/* Both sliders, as the Figma component VerticalSlider */
#define SLIDER_Y      92
#define SLIDER_WIDTH  50
#define SLIDER_HEIGHT 170
#define BAR_X         12  /* The track and the level, from the left of the slider */
#define BAR_WIDTH     26
#define HANDLE_HEIGHT 5
#define BAR_GAP       4   /* Between the handle and the two bars */

#define WIFI_PULSE_MS 600

/* A tap outside this, which holds all the controls, closes the pop-up. One inside that misses them does nothing */
#define CONTROLS_LEFT   70
#define CONTROLS_RIGHT  290
#define CONTROLS_TOP    45
#define CONTROLS_BOTTOM 340

/* Valid only while the screen is open */
static lv_obj_t * s_volume;
static lv_obj_t * s_brightness;
static lv_obj_t * s_mute;
static lv_obj_t * s_wifi_icon;
static ui_wifi_t s_wifi;
static int s_volume_limit;  /* The volume slider stops here */

static void draw_bar(lv_draw_ctx_t * ctx, lv_color_t color, lv_coord_t radius,
                     lv_coord_t x1, lv_coord_t y1, lv_coord_t x2, lv_coord_t y2)
{
    if(y2 < y1) return;  /* At the end of the slider there is no room for it */
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = color;
    dsc.radius = radius;
    const lv_area_t area = {x1, y1, x2, y2};
    lv_draw_rect(ctx, &dsc, &area);
}

/* A handle with the track above it and the level below it. Drawn here, because lv_slider cannot leave the gaps */
static void draw_slider(lv_event_t * e)
{
    lv_obj_t * slider = lv_event_get_target(e);
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(slider, &a);

    const int32_t min = lv_slider_get_min_value(slider);
    const int32_t range = lv_slider_get_max_value(slider) - min;
    const int32_t from_top = min + range - lv_slider_get_value(slider);
    const lv_coord_t handle = (lv_coord_t)(a.y1 + (from_top * (SLIDER_HEIGHT - HANDLE_HEIGHT) + (range - 1) / 2) / range);
    const lv_coord_t bar_x1 = a.x1 + BAR_X, bar_x2 = bar_x1 + BAR_WIDTH - 1;

    draw_bar(ctx, ui_colors.track, 9, bar_x1, a.y1, bar_x2, handle - BAR_GAP);
    draw_bar(ctx, ui_colors.accent, 9, bar_x1, handle + HANDLE_HEIGHT + BAR_GAP, bar_x2, a.y2);
    draw_bar(ctx, ui_colors.text_blue, 2, a.x1, handle, a.x2, handle + HANDLE_HEIGHT - 1);
}

static lv_obj_t * add_slider(lv_obj_t * screen, lv_coord_t x, int min, int max, int value, lv_event_cb_t changed)
{
    lv_obj_t * slider = lv_slider_create(screen);
    lv_obj_remove_style_all(slider);
    lv_obj_set_pos(slider, x, SLIDER_Y);
    lv_obj_set_size(slider, SLIDER_WIDTH, SLIDER_HEIGHT);
    lv_obj_set_ext_click_area(slider, 10);
    lv_obj_clear_flag(slider, LV_OBJ_FLAG_GESTURE_BUBBLE);  /* Dragging it is no swipe */
    lv_slider_set_range(slider, min, max);
    lv_slider_set_value(slider, value, LV_ANIM_OFF);
    lv_obj_add_event_cb(slider, draw_slider, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(slider, changed, LV_EVENT_VALUE_CHANGED, NULL);
    return slider;
}

static lv_obj_t * add_icon(lv_obj_t * parent, const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * icon = lv_img_create(parent);
    lv_img_set_src(icon, image);
    lv_obj_set_style_img_recolor(icon, ui_colors.icon, 0);
    lv_obj_set_style_img_recolor_opa(icon, LV_OPA_COVER, 0);
    lv_obj_set_pos(icon, x, y);
    return icon;
}

/* A plain object, which can be tapped */
static lv_obj_t * add_round_button(lv_obj_t * screen, lv_coord_t x, lv_coord_t y, lv_coord_t size)
{
    lv_obj_t * button = lv_obj_create(screen);
    lv_obj_remove_style_all(button);
    lv_obj_set_pos(button, x, y);
    lv_obj_set_size(button, size, size);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent_soft, 0);
    return button;
}

static void show_muted(bool muted)
{
    if(muted) lv_obj_add_state(s_mute, LV_STATE_CHECKED);
    else lv_obj_clear_state(s_mute, LV_STATE_CHECKED);
}

static void on_volume(lv_event_t * e)
{
    lv_obj_t * slider = lv_event_get_target(e);
    if(lv_slider_get_value(slider) > s_volume_limit) lv_slider_set_value(slider, s_volume_limit, LV_ANIM_OFF);
    /* Or the change would not be heard */
    if(lv_obj_has_state(s_mute, LV_STATE_CHECKED)) {
        show_muted(false);
        ui_event_set_muted(false);
    }
    ui_event_set_volume(lv_slider_get_value(slider));
}

static void on_brightness(lv_event_t * e)
{
    ui_event_set_brightness(lv_slider_get_value(lv_event_get_target(e)));
}

static void on_mute(lv_event_t * e)
{
    LV_UNUSED(e);
    const bool muted = !lv_obj_has_state(s_mute, LV_STATE_CHECKED);
    show_muted(muted);
    ui_event_set_muted(muted);
}

static void on_tap(lv_event_t * e)
{
    LV_UNUSED(e);
    lv_indev_t * indev = lv_indev_get_act();
    if(!indev) return;
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    if(p.x < CONTROLS_LEFT || p.x >= CONTROLS_RIGHT || p.y < CONTROLS_TOP || p.y >= CONTROLS_BOTTOM) ui_back();
}

static void on_wifi(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_WifiListScreen);
}

/* The red cross on the Wi-Fi symbol, as WifiStatusScreen marks a failure */
static void draw_wifi_mark(lv_event_t * e)
{
    if(s_wifi != UI_QUICK_WIFI_NO_INTERNET && s_wifi != UI_QUICK_WIFI_FAILED) return;
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);

    lv_draw_line_dsc_t dsc;
    lv_draw_line_dsc_init(&dsc);
    dsc.color = ui_colors.mood_sad;
    dsc.width = 3;
    dsc.round_start = 1;
    dsc.round_end = 1;
    const lv_coord_t left = a.x2 - 8, right = a.x2 - 1, top = a.y2 - 10, bottom = a.y2 - 3;
    const lv_point_t lines[2][2] = {{{left, top}, {right, bottom}}, {{left, bottom}, {right, top}}};
    for(int i = 0; i < 2; i++) lv_draw_line(ctx, &dsc, &lines[i][0], &lines[i][1]);
}

static void set_icon_opa(void * icon, int32_t opa)
{
    lv_obj_set_style_img_opa(icon, (lv_opa_t)opa, 0);
}

static void show_wifi(ui_wifi_t wifi)
{
    s_wifi = wifi;
    const bool pale = wifi == UI_QUICK_WIFI_DISCONNECTED || wifi == UI_QUICK_WIFI_FAILED;
    lv_obj_set_style_img_recolor(s_wifi_icon, pale ? ui_colors.accent : ui_colors.icon, 0);

    lv_anim_del(s_wifi_icon, set_icon_opa);
    set_icon_opa(s_wifi_icon, LV_OPA_COVER);
    if(wifi == UI_QUICK_WIFI_CONNECTING) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_wifi_icon);
        lv_anim_set_exec_cb(&a, set_icon_opa);
        lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_20);
        lv_anim_set_time(&a, WIFI_PULSE_MS);
        lv_anim_set_playback_time(&a, WIFI_PULSE_MS);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&a);
    }
    lv_obj_invalidate(s_wifi_icon);
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");  /* Figma 36:894 */
    lv_obj_add_event_cb(screen, on_tap, LV_EVENT_CLICKED, NULL);

    /* Figma 58698:530 and 58698:534. Halfway until the real values are filled in. Brightness starts at 5, because
     * below that the screen cannot be read */
    s_volume_limit = 100;
    s_volume = add_slider(screen, 95, 0, 100, 50, on_volume);
    UI_NAME(s_volume, "VolumeSlider");
    s_brightness = add_slider(screen, 215, 5, 100, 53, on_brightness);
    UI_NAME(s_brightness, "BrightnessSlider");

    /* Figma 58698:538 and 36:925 */
    lv_obj_t * volume_icon = add_icon(screen, &ui_img_volume_up, 106, 56);
    UI_NAME(volume_icon, "VolumeIcon");
    LV_UNUSED(volume_icon);
    lv_obj_t * bright_icon = add_icon(screen, &ui_img_brightness, 226, 56);
    UI_NAME(bright_icon, "BrightIcon");
    LV_UNUSED(bright_icon);

    /* Figma 58698:540. While muted, it has a round background 45 px across */
    s_mute = add_round_button(screen, 106, 272, 27);
    lv_obj_set_style_transform_width(s_mute, 9, 0);
    lv_obj_set_style_transform_height(s_mute, 9, 0);
    lv_obj_set_style_bg_opa(s_mute, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_ext_click_area(s_mute, 10);
    lv_obj_add_event_cb(s_mute, on_mute, LV_EVENT_CLICKED, NULL);
    add_icon(s_mute, &ui_img_volume_off, 0, 0);
    UI_NAME(s_mute, "MuteButton");

    /* Figma 36:983 */
    lv_obj_t * dim_icon = add_icon(screen, &ui_img_bedtime, 226, 272);
    UI_NAME(dim_icon, "DimIcon");
    LV_UNUSED(dim_icon);

    /* Figma 41:3173 and 36:949. A tap opens the list of networks */
    lv_obj_t * wifi_button = add_round_button(screen, 157, 288, 46);
    lv_obj_add_event_cb(wifi_button, on_wifi, LV_EVENT_CLICKED, NULL);
    lv_obj_set_style_bg_opa(wifi_button, LV_OPA_COVER, 0);
    UI_NAME(wifi_button, "WifiButton");
    s_wifi_icon = add_icon(screen, &ui_img_quick_wifi, 166, 297);
    lv_obj_add_event_cb(s_wifi_icon, draw_wifi_mark, LV_EVENT_DRAW_POST, NULL);
    UI_NAME(s_wifi_icon, "WifiIcon");
    s_wifi = UI_QUICK_WIFI_CONNECTED;
}

void ui_QuickSettingsScreen_set_volume(int percent, bool muted)
{
    if(!ui_is_open(&ui_QuickSettingsScreen)) return;
    lv_slider_set_value(s_volume, LV_MIN(percent, s_volume_limit), LV_ANIM_OFF);
    show_muted(muted);
}

void ui_QuickSettingsScreen_set_volume_limit(int percent)
{
    if(!ui_is_open(&ui_QuickSettingsScreen)) return;
    s_volume_limit = percent;
    if(lv_slider_get_value(s_volume) > percent) lv_slider_set_value(s_volume, percent, LV_ANIM_OFF);
}

void ui_QuickSettingsScreen_set_brightness(int percent)
{
    if(!ui_is_open(&ui_QuickSettingsScreen)) return;
    lv_slider_set_value(s_brightness, percent, LV_ANIM_OFF);
}

void ui_QuickSettingsScreen_set_wifi(ui_wifi_t wifi)
{
    if(!ui_is_open(&ui_QuickSettingsScreen) || wifi == s_wifi) return;  /* The same again would restart the fading */
    show_wifi(wifi);
}

const ui_screen_t ui_QuickSettingsScreen = {
    .name = "QuickSettingsScreen",
    .create = create,
    .overlay = true,
};
