#include "../ui.h"

#include <string.h>

#define STEP_MS       400   /* Each level of the signal, while connecting */
#define CLOSE_MS      2000  /* Connected stays this long */
#define TOO_EARLY_MS  500   /* After Retry, Cancel is where a second tap or a missed touch read would press it */

/* One for each ui_wifi_state_t */
static const struct {
    const char * title;
    const char * message;  /* NULL unless it failed */
} TEXTS[] = {
    [UI_WIFI_CONNECTING]     = {"Connecting...", NULL},
    [UI_WIFI_CONNECTED]      = {"Connected", NULL},
    [UI_WIFI_WRONG_PASSWORD] = {"Wrong password", "Check it and try again."},
    [UI_WIFI_NOT_FOUND]      = {"Not found", "Is it on and nearby?"},
    [UI_WIFI_NO_INTERNET]    = {"No internet", "Is the router online?"},
};

/* The three Figma frames: 58730:538, 58730:550 and 58730:559 */
enum { CONNECTING, CONNECTED, FAILED };
static const struct {
    lv_coord_t title_y, title_width;
    const lv_img_dsc_t * mascot;
    lv_point_t mascot_at, signal_at;
    lv_coord_t name_y, name_width;
} FRAMES[] = {
    [CONNECTING] = {40, 240, &ui_img_mascot5, {58, 84}, {188, 76}, 196, 280},
    [CONNECTED]  = {40, 240, &ui_img_mascot3, {84, 84}, {180, 113}, 268, 260},
    [FAILED]     = {44, 260, &ui_img_mascot4, {72, 77}, {188, 74}, 178, 280},
};

/* Kept while the screen is closed, see ui_WifiStatusScreen_set */
static ui_wifi_state_t s_state = UI_WIFI_CONNECTING;
static char s_name[33];
static bool s_joining;  /* The service said that it is joining, and has not taken that back */
static bool s_stopped;  /* It took it back, so the screen goes back */

/* What the user typed last, to correct it if it was wrong. Wiped when the screen closes */
static char s_password[65];
static char s_password_name[33];

/* Valid only while the screen is open */
static lv_obj_t * s_title, * s_mascot, * s_signal, * s_mark, * s_network, * s_message, * s_cancel, * s_retry;
static lv_timer_t * s_timer;
static uint32_t s_since;    /* When the present state began to show */
static uint32_t s_retried;  /* When Retry was last pressed */
static uint8_t s_level;     /* Of the signal */

static void show_level(uint8_t level)
{
    if(level == s_level) return;
    s_level = level;
    ui_WifiSignal_set_level(s_signal, level);
}

static void show_if(lv_obj_t * obj, bool shown)
{
    if(shown) lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

/* Puts everything where the frame of the state has it. The widgets stay, so that a button under a finger does not turn
 * into another one. */
static void show(void)
{
    const bool failed = TEXTS[s_state].message != NULL;
    const int frame = failed ? FAILED : s_state == UI_WIFI_CONNECTED ? CONNECTED : CONNECTING;

    lv_label_set_text(s_title, TEXTS[s_state].title);  /* Not static: LONG_DOT writes into the text */
    lv_obj_set_pos(s_title, (LV_HOR_RES - FRAMES[frame].title_width) / 2, FRAMES[frame].title_y);
    lv_obj_set_width(s_title, FRAMES[frame].title_width);

    lv_img_set_src(s_mascot, FRAMES[frame].mascot);
    lv_obj_set_pos(s_mascot, FRAMES[frame].mascot_at.x, FRAMES[frame].mascot_at.y);

    lv_obj_set_pos(s_signal, FRAMES[frame].signal_at.x, FRAMES[frame].signal_at.y);
    show_level(failed ? 0 : frame == CONNECTED ? 3 : 1);
    show_if(s_mark, failed);

    lv_obj_set_pos(s_network, (LV_HOR_RES - FRAMES[frame].name_width) / 2, FRAMES[frame].name_y);
    lv_obj_set_width(s_network, FRAMES[frame].name_width);
    lv_label_set_text(s_network, s_name);

    lv_label_set_text(s_message, failed ? TEXTS[s_state].message : "");
    show_if(s_message, failed);

    lv_obj_set_x(s_cancel, failed ? 52 : 119);
    show_if(s_cancel, frame != CONNECTED);
    show_if(s_retry, failed);
}

/* volatile, or the compiler may leave out writes to memory that is not read again */
static void forget_password(void)
{
    volatile char * p = s_password;
    for(size_t i = 0; i < sizeof(s_password); i++) p[i] = 0;
}

static void on_password(const char * password)
{
    if(password[0] == '\0') return;  /* Nothing to try */
    forget_password();
    lv_snprintf(s_password, sizeof(s_password), "%s", password);
    ui_event_wifi_join(s_password_name, s_password);
    ui_open(&ui_WifiStatusScreen);  /* If it is open already, the keyboard is gone and this does nothing */
    s_retried = lv_tick_get();      /* Cancel is near the keyboard's return key */
}

void ui_WifiStatusScreen_ask_password(const char * name)
{
    if(strcmp(name, s_password_name) != 0) {
        forget_password();
        lv_snprintf(s_password_name, sizeof(s_password_name), "%s", name);
    }
    char prompt[64];
    lv_snprintf(prompt, sizeof(prompt), "Password for %s", s_password_name);
    ui_KeyboardScreen_open(&(ui_keyboard_t){
        .prompt = prompt, .text = s_password, .max_length = 64, .password = true, .confirmed = on_password,
    });
}

/* The screen may be closed when this returns */
static void cancel(void)
{
    ui_event_wifi_cancel();  /* Does nothing once it is connected, or has failed */
    ui_back();
}

static void on_cancel(lv_event_t * e)
{
    LV_UNUSED(e);
    if(lv_tick_elaps(s_retried) >= TOO_EARLY_MS) cancel();
}

static void on_retry(lv_event_t * e)
{
    LV_UNUSED(e);
    s_retried = lv_tick_get();
    if(s_state == UI_WIFI_WRONG_PASSWORD) ui_WifiStatusScreen_ask_password(s_name);  /* The same would fail again */
    else if(!ui_event_wifi_retry()) ui_back();  /* The network was forgotten */
}

static bool swipe(lv_dir_t direction)
{
    if(direction != LV_DIR_RIGHT) return false;
    cancel();
    return true;
}

static void on_timer(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    if(s_state == UI_WIFI_CONNECTING && !s_stopped) {
        show_level((uint8_t)(1 + lv_tick_elaps(s_since) / STEP_MS % 3));
    }
    else if(ui_has_overlay()) {
        s_since = lv_tick_get();  /* ui_back() would close that instead. Connected shows again when it is gone */
    }
    else if(s_stopped || (s_state == UI_WIFI_CONNECTED && lv_tick_elaps(s_since) >= CLOSE_MS)) {
        ui_back();
    }
}

static lv_obj_t * add_text(lv_obj_t * parent, lv_style_t * style, lv_coord_t x, lv_coord_t y, lv_coord_t width,
                           const lv_font_t * font)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, font->line_height);
    return label;
}

static lv_obj_t * add_button(lv_obj_t * screen, lv_coord_t x, const char * text, lv_color_t color, lv_event_cb_t clicked)
{
    lv_obj_t * button = lv_obj_create(screen);
    lv_obj_remove_style_all(button);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(button, color, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(button, x, 252);
    lv_obj_set_size(button, 122, 48);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t * label = lv_label_create(button);
    lv_obj_add_style(label, &ui_style_text_key, 0);
    lv_label_set_text_static(label, text);
    lv_obj_center(label);
    return button;
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 58730:540, 58730:552, 58730:561 */
    s_title = add_text(screen, &ui_style_text_title, 60, 40, 240, &ui_font_mogra_28);
    UI_NAME(s_title, "Title");

    /* Figma 58730:541, 58730:553, 58730:562 */
    s_mascot = lv_img_create(screen);
    UI_NAME(s_mascot, "Mascot");

    /* Figma 58730:543, 58730:554, 58730:563 */
    s_signal = ui_WifiSignal_create(screen);
    s_level = 0;
    UI_NAME(s_signal, "WifiSymbol");

    /* Figma 58730:567 */
    s_mark = lv_img_create(screen);
    lv_img_set_src(s_mark, &ui_img_cross);
    lv_obj_set_style_img_recolor(s_mark, ui_colors.error, 0);
    lv_obj_set_style_img_recolor_opa(s_mark, LV_OPA_COVER, 0);
    lv_obj_set_pos(s_mark, 262, 130);

    /* Figma 58730:547, 58730:558, 58730:569 */
    s_network = add_text(screen, &ui_style_text_body, 40, 196, 280, &ui_font_mogra_23);
    lv_obj_add_style(s_network, &ui_style_text_black, 0);
    UI_NAME(s_network, "NetworkName");

    /* Figma 58730:570 */
    s_message = add_text(screen, &ui_style_text_body, 40, 206, 280, &ui_font_mogra_23);

    /* Figma 58730:548, 58730:571 and 58730:573 */
    s_cancel = add_button(screen, 119, "Cancel", ui_colors.accent_soft, on_cancel);
    s_retry = add_button(screen, 186, "Retry", ui_colors.text_blue, on_retry);
    lv_obj_set_style_text_color(lv_obj_get_child(s_retry, 0), ui_colors.background, 0);

    s_since = lv_tick_get();
    s_retried = s_since - TOO_EARLY_MS;
    show();
    s_timer = lv_timer_create(on_timer, 100, NULL);

    /* ui-check counts a hidden object with a name as one that Figma does not have */
    if(!lv_obj_has_flag(s_cancel, LV_OBJ_FLAG_HIDDEN)) {
        UI_NAME(s_cancel, "CancelButton");
        UI_NAME(lv_obj_get_child(s_cancel, 0), "CancelLabel");
    }
    if(!lv_obj_has_flag(s_retry, LV_OBJ_FLAG_HIDDEN)) {
        UI_NAME(s_mark, "FailedMark");
        UI_NAME(s_message, "Message");
        UI_NAME(s_retry, "MainButton");
        UI_NAME(lv_obj_get_child(s_retry, 0), "MainLabel");
    }
}

static void destroy(void)
{
    lv_timer_del(s_timer);
    forget_password();
}

void ui_WifiStatusScreen_set(ui_wifi_state_t state, const char * name)
{
    const bool changed = state != s_state || strcmp(name, s_name) != 0;
    s_state = state;
    lv_snprintf(s_name, sizeof(s_name), "%s", name);
    s_joining = state == UI_WIFI_CONNECTING;
    s_stopped = false;
    if(!changed || !ui_is_open(&ui_WifiStatusScreen)) return;
    s_since = lv_tick_get();
    show();
}

void ui_WifiStatusScreen_stopped(void)
{
    /* The timer goes back, because this may be called while the screen manager is busy opening a screen */
    if(s_joining) s_stopped = true;
    s_joining = false;
}

const ui_screen_t ui_WifiStatusScreen = {
    .name = "WifiStatusScreen",
    .create = create,
    .destroy = destroy,
    .swipe = swipe,
};
