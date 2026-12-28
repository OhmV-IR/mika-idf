#include "../ui.h"

#include <string.h>

#define BLINK_MS      600  /* How long the symbol is pale, and then dark, while connecting */
#define TOO_EARLY_MS  500  /* After Retry, Cancel is where a second tap or a missed touch read would press it */
#define BATTERY_LOW   20   /* Percent */
#define LONGEST_MS    90000  /* Leaving other headphones, pairing and giving up take less. If it is lost how it went, the
                              * screen does not wait forever */

/* One for each ui_headphones_state_t */
static const char * const FAILURES[] = {
    [UI_HEADPHONES_CONNECTING] = NULL,
    [UI_HEADPHONES_CONNECTED]  = NULL,
    [UI_HEADPHONES_NOT_FOUND]  = "Are they on and nearby?",
    [UI_HEADPHONES_NOT_PAIRED] = "Is pairing mode on?",
    [UI_HEADPHONES_NO_MUSIC]   = "They cannot play music.",
};

/* The Figma frames: 58806:1430, 58806:1444 and 58806:1481 */
enum { CONNECTING, CONNECTED, FAILED };
static const struct {
    const char * title;
    lv_coord_t title_y, title_width;
    const lv_img_dsc_t * mascot;
    lv_point_t mascot_at, symbol_at;
    lv_coord_t name_y, name_width;
} FRAMES[] = {
    [CONNECTING] = {"Connecting...", 40, 240, &ui_img_mascot5, {58, 84}, {188, 82}, 196, 280},
    [CONNECTED]  = {"Connected", 28, 240, &ui_img_mascot_connected, {98, 66}, {178, 78}, 192, 260},
    [FAILED]     = {"Can't connect", 44, 260, &ui_img_mascot4, {72, 77}, {188, 76}, 178, 280},
};

/* Kept while the screen is closed, see ui_BluetoothStatusScreen_set */
static ui_headphones_state_t s_state = UI_HEADPHONES_CONNECTING;
static char s_name[33];
static int s_percent = -1;

/* Valid only while the screen is open */
static lv_obj_t * s_title, * s_mascot, * s_symbol, * s_mark, * s_headphones, * s_message;
static lv_obj_t * s_battery, * s_battery_text;
static lv_obj_t * s_cancel, * s_retry, * s_disconnect;
static lv_timer_t * s_timer;
static bool s_stopped;      /* The screen goes back */
static uint32_t s_since;    /* When the present state began to show */
static uint32_t s_retried;  /* When Retry was last pressed */

static int frame_of(ui_headphones_state_t state)
{
    return FAILURES[state] ? FAILED : state == UI_HEADPHONES_CONNECTED ? CONNECTED : CONNECTING;
}

static void show_if(lv_obj_t * obj, bool shown)
{
    if(shown) lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static void color_symbol(lv_color_t color)
{
    if(lv_obj_get_style_img_recolor(s_symbol, 0).full == color.full) return;  /* Or it is drawn again */
    lv_obj_set_style_img_recolor(s_symbol, color, 0);
}

/* Puts everything where the frame of the state has it. The widgets stay, so that a button under a finger does not turn
 * into another one. */
static void show(void)
{
    const int frame = frame_of(s_state);
    lv_label_set_text(s_title, FRAMES[frame].title);  /* Not static: LONG_DOT writes into the text */
    lv_obj_set_pos(s_title, (LV_HOR_RES - FRAMES[frame].title_width) / 2, FRAMES[frame].title_y);
    lv_obj_set_width(s_title, FRAMES[frame].title_width);

    lv_img_set_src(s_mascot, FRAMES[frame].mascot);
    lv_obj_set_pos(s_mascot, FRAMES[frame].mascot_at.x, FRAMES[frame].mascot_at.y);

    lv_obj_set_pos(s_symbol, FRAMES[frame].symbol_at.x, FRAMES[frame].symbol_at.y);
    color_symbol(frame == CONNECTED ? ui_colors.icon : ui_colors.accent);
    show_if(s_mark, frame == FAILED);

    lv_obj_set_pos(s_headphones, (LV_HOR_RES - FRAMES[frame].name_width) / 2, FRAMES[frame].name_y);
    lv_obj_set_width(s_headphones, FRAMES[frame].name_width);
    lv_label_set_text(s_headphones, s_name);

    lv_label_set_text(s_message, frame == FAILED ? FAILURES[s_state] : "");
    show_if(s_message, frame == FAILED);

    if(s_percent < 0) lv_label_set_text(s_battery_text, "Battery unknown");
    else lv_label_set_text_fmt(s_battery_text, "Battery %d%%", LV_MIN(s_percent, 100));
    lv_obj_invalidate(s_battery);
    show_if(s_battery, frame == CONNECTED);

    lv_obj_set_x(s_cancel, frame == FAILED ? 52 : 119);
    show_if(s_cancel, frame != CONNECTED);
    show_if(s_retry, frame == FAILED);
    show_if(s_disconnect, frame == CONNECTED);
}

/* Figma: BatteryIcon 58806:1456 */
static void draw_battery(lv_event_t * e)
{
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);

    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_opa = LV_OPA_TRANSP;
    dsc.border_color = ui_colors.text_blue;
    dsc.border_width = 2;
    dsc.radius = 4;
    const lv_area_t outline = {a.x1, a.y1, (lv_coord_t)(a.x1 + 27), a.y2};
    lv_draw_rect(ctx, &dsc, &outline);

    dsc.bg_opa = LV_OPA_COVER;
    dsc.bg_color = ui_colors.text_blue;
    dsc.border_width = 0;
    dsc.radius = 1;
    const lv_area_t tip = {(lv_coord_t)(a.x1 + 29), (lv_coord_t)(a.y1 + 5), a.x2, (lv_coord_t)(a.y1 + 10)};
    lv_draw_rect(ctx, &dsc, &tip);

    const lv_coord_t level = (lv_coord_t)((LV_CLAMP(0, s_percent, 100) * 20 + 50) / 100);
    if(level == 0) return;
    if(s_percent <= BATTERY_LOW) dsc.bg_color = ui_colors.error;
    const lv_area_t fill = {(lv_coord_t)(a.x1 + 4), (lv_coord_t)(a.y1 + 4), (lv_coord_t)(a.x1 + 3 + level),
                            (lv_coord_t)(a.y1 + 11)};
    lv_draw_rect(ctx, &dsc, &fill);
}

static void on_cancel(lv_event_t * e)
{
    LV_UNUSED(e);
    if(lv_tick_elaps(s_retried) < TOO_EARLY_MS) return;
    if(!FAILURES[s_state]) ui_event_headphones_disconnect();  /* After a failure there is nothing to stop */
    ui_back();
}

static void on_disconnect(lv_event_t * e)
{
    LV_UNUSED(e);
    if(lv_tick_elaps(s_retried) < TOO_EARLY_MS) return;
    ui_event_headphones_disconnect();
    ui_back();
}

static void on_retry(lv_event_t * e)
{
    LV_UNUSED(e);
    s_retried = lv_tick_get();
    ui_event_headphones_retry();
}

static void on_timer(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    if(s_stopped) {
        if(ui_has_overlay()) return;  /* It would close that instead */
        ui_ignore_touch();            /* Or a finger that rests on the glass would press what comes in under it */
        ui_back();
    }
    else if(s_state == UI_HEADPHONES_CONNECTING) {
        color_symbol(lv_tick_elaps(s_since) / BLINK_MS % 2 ? ui_colors.icon : ui_colors.accent);
        if(lv_tick_elaps(s_since) > LONGEST_MS) s_stopped = true;
    }
}

static lv_obj_t * add_symbol(lv_obj_t * screen, const lv_img_dsc_t * image, lv_color_t color)
{
    lv_obj_t * symbol = lv_img_create(screen);
    lv_img_set_src(symbol, image);
    lv_obj_set_style_img_recolor(symbol, color, 0);
    lv_obj_set_style_img_recolor_opa(symbol, LV_OPA_COVER, 0);
    return symbol;
}

/* Figma 58806:1455 and 58806:1474. As wide as the icon and the text */
static void add_battery(lv_obj_t * screen)
{
    s_battery = lv_obj_create(screen);
    lv_obj_remove_style_all(s_battery);
    lv_obj_clear_flag(s_battery, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_battery, LV_SIZE_CONTENT, ui_font_mogra_20.line_height);
    lv_obj_align(s_battery, LV_ALIGN_TOP_MID, 0, 221);

    lv_obj_t * icon = lv_obj_create(s_battery);
    lv_obj_remove_style_all(icon);
    lv_obj_clear_flag(icon, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(icon, 0, 4);
    lv_obj_set_size(icon, 31, 16);
    lv_obj_add_event_cb(icon, draw_battery, LV_EVENT_DRAW_MAIN, NULL);

    s_battery_text = lv_label_create(s_battery);
    lv_obj_add_style(s_battery_text, &ui_style_text_key, 0);
    lv_obj_set_style_text_color(s_battery_text, ui_colors.text_blue, 0);
    lv_obj_set_x(s_battery_text, 39);
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_title = ui_add_line(screen, &ui_style_text_title, &ui_font_mogra_28, 60, 40, 240);
    UI_NAME(s_title, "Title");
    s_mascot = lv_img_create(screen);
    UI_NAME(s_mascot, "Mascot");
    s_symbol = add_symbol(screen, &ui_img_headphones_large, ui_colors.accent);
    UI_NAME(s_symbol, "HeadphonesSymbol");
    s_mark = add_symbol(screen, &ui_img_cross, ui_colors.error);
    lv_obj_set_pos(s_mark, 262, 130);
    s_headphones = ui_add_line(screen, &ui_style_text_body, &ui_font_mogra_23, 40, 196, 280);
    lv_obj_add_style(s_headphones, &ui_style_text_black, 0);
    UI_NAME(s_headphones, "HeadphonesName");
    s_message = ui_add_line(screen, &ui_style_text_body, &ui_font_mogra_23, 40, 206, 280);
    add_battery(screen);
    s_cancel = ui_add_button(screen, "Cancel", 119, 252, 122, false, on_cancel);
    s_retry = ui_add_button(screen, "Retry", 186, 252, 122, true, on_retry);
    s_disconnect = ui_add_button(screen, "Disconnect", 105, 254, 150, false, on_disconnect);

    s_stopped = false;
    s_since = lv_tick_get();
    s_retried = s_since - TOO_EARLY_MS;
    show();
    s_timer = lv_timer_create(on_timer, 100, NULL);

    /* ui-check counts a hidden object with a name as one that Figma does not have */
    const int frame = frame_of(s_state);
    if(frame == CONNECTED) {
        UI_NAME(s_battery, "Battery");
        UI_NAME(lv_obj_get_child(s_battery, 0), "BatteryIcon");
        UI_NAME(s_battery_text, "BatteryText");
        UI_NAME(s_disconnect, "DisconnectButton");
        UI_NAME(lv_obj_get_child(s_disconnect, 0), "DisconnectLabel");
    }
    else {
        UI_NAME(s_cancel, "CancelButton");
        UI_NAME(lv_obj_get_child(s_cancel, 0), "CancelLabel");
    }
    if(frame == FAILED) {
        UI_NAME(s_mark, "FailedMark");
        UI_NAME(s_message, "Message");
        UI_NAME(s_retry, "MainButton");
        UI_NAME(lv_obj_get_child(s_retry, 0), "MainLabel");
    }
}

static void destroy(void)
{
    lv_timer_del(s_timer);
}

void ui_BluetoothStatusScreen_set(ui_headphones_state_t state, const char * name, int battery)
{
    const bool changed = state != s_state || battery != s_percent || strcmp(name, s_name) != 0;
    if(state != s_state) s_since = lv_tick_get();
    s_state = state;
    s_percent = battery;
    lv_snprintf(s_name, sizeof(s_name), "%s", name);
    if(!ui_is_open(&ui_BluetoothStatusScreen)) return;
    s_stopped = false;
    if(changed) show();
}

void ui_BluetoothStatusScreen_stopped(void)
{
    /* The timer goes back, because this may be called while the screen manager is busy opening a screen */
    if(ui_is_open(&ui_BluetoothStatusScreen)) s_stopped = true;
    else ui_forget(&ui_BluetoothStatusScreen);
}

const ui_screen_t ui_BluetoothStatusScreen = {
    .name = "BluetoothStatusScreen",
    .create = create,
    .destroy = destroy,
};
