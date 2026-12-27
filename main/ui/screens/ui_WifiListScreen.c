#include "../ui.h"

#define MOST_ROWS  20     /* With 8 of them saved, the list and the keyboard over it fit in the LVGL heap */
#define SCAN_MS    10000  /* Between two scans */
#define QUIET_MS   1000   /* The rows change no sooner after a touch */
#define STEP_MS    400    /* Each level of the signal, while scanning */

typedef enum { VIEW_NONE, VIEW_SCANNING, VIEW_LIST, VIEW_EMPTY } view_t;

/* The names that tools/ui_check and tools/bench know the rows by */
static const char * const ROW_NAMES[MOST_ROWS] = {
    "NetworkRow",     "NetworkRow #2",  "NetworkRow #3",  "NetworkRow #4",  "NetworkRow #5",
    "NetworkRow #6",  "NetworkRow #7",  "NetworkRow #8",  "NetworkRow #9",  "NetworkRow #10",
    "NetworkRow #11", "NetworkRow #12", "NetworkRow #13", "NetworkRow #14", "NetworkRow #15",
    "NetworkRow #16", "NetworkRow #17", "NetworkRow #18", "NetworkRow #19", "NetworkRow #20",
};

/* The newest that ui_WifiListScreen_set got, and what the rows show, which lags behind while the screen is touched */
static ui_wifi_network_t s_found[MOST_ROWS], s_shown[MOST_ROWS];
static int s_found_count, s_shown_count;
static bool s_scanning;
static bool s_waiting;  /* s_found is not shown yet */

/* Valid only while the screen is open */
static lv_obj_t * s_screen, * s_list, * s_signal;
static lv_obj_t * s_rows[MOST_ROWS];
static lv_timer_t * s_timer;
static view_t s_view;
static uint32_t s_asked_at;  /* When the last scan was asked for */
static uint32_t s_since;     /* When the signal began to move */

static bool s_left_to_join;      /* A row was tapped, and the list has not moved since */
static lv_coord_t s_come_back;   /* Where the list was when the screen closed for that */

/* ---- Rows ---- */
static void on_row(lv_event_t * e)
{
    const ui_wifi_network_t * network = &s_shown[(intptr_t)lv_event_get_user_data(e)];
    s_left_to_join = true;
    if(network->saved) {
        if(ui_event_wifi_join_saved(network->name)) ui_open(&ui_WifiStatusScreen);
    }
    else if(!network->secured) {
        ui_event_wifi_join(network->name, "");
        ui_open(&ui_WifiStatusScreen);
    }
    else {
        ui_WifiStatusScreen_ask_password(network->name);
    }
}

static void on_forget(lv_event_t * e)
{
    const ui_wifi_network_t * network = &s_shown[(intptr_t)lv_event_get_user_data(e)];
    ui_event_wifi_forget(network->name, network->secured);
}

static void on_scroll_begin(lv_event_t * e)
{
    LV_UNUSED(e);
    s_left_to_join = false;
}

/* Puts the networks into the rows there are, so that the list stays where it was scrolled to */
static void show_rows(void)
{
    const lv_coord_t scrolled = s_shown_count ? lv_obj_get_scroll_y(s_list) : s_come_back;
    while(s_shown_count > s_found_count) ui_SettingsList_remove(s_rows[--s_shown_count]);

    for(int i = 0; i < s_found_count; i++) {
        void * const number = (void *)(intptr_t)i;  // NOLINT(performance-no-int-to-ptr): only kept, never followed
        if(i >= s_shown_count) {
            s_rows[i] = ui_WifiRow_create(s_list, on_row, number);
            UI_NAME(s_rows[i], ROW_NAMES[i]);
        }
        s_shown[i] = s_found[i];
        ui_WifiRow_set(s_rows[i], &s_shown[i], on_forget, number);
    }
    s_shown_count = s_found_count;
    s_come_back = 0;
    ui_SettingsList_scroll_to(s_list, scrolled);
}

/* ---- The three states ---- */
static lv_obj_t * add_mascot(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * mascot = lv_img_create(s_screen);
    lv_img_set_src(mascot, image);
    lv_obj_set_pos(mascot, x, y);
    UI_NAME(mascot, "Mascot");
    return mascot;
}

static void add_message(const char * text, lv_coord_t y, lv_coord_t lines)
{
    lv_obj_t * message = lv_label_create(s_screen);
    lv_obj_add_style(message, &ui_style_text_body, 0);
    lv_obj_set_style_text_align(message, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(message, text);
    lv_obj_set_pos(message, 40, y);
    lv_obj_set_size(message, 280, (lv_coord_t)(lines * ui_font_mogra_23.line_height));
    UI_NAME(message, "Message");
}

static void show_view(view_t view);

static void on_scan_again(lv_event_t * e)
{
    LV_UNUSED(e);
    show_view(VIEW_SCANNING);  /* This deletes the button */
    s_scanning = true;
    s_asked_at = lv_tick_get();
    ui_event_wifi_scan();
}

static void add_scan_button(void)
{
    lv_obj_t * button = lv_obj_create(s_screen);
    lv_obj_remove_style_all(button);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(button, ui_colors.text_blue, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(button, 105, 252);
    lv_obj_set_size(button, 150, 48);
    lv_obj_add_event_cb(button, on_scan_again, LV_EVENT_CLICKED, NULL);
    UI_NAME(button, "MainButton");

    lv_obj_t * label = lv_label_create(button);
    lv_obj_add_style(label, &ui_style_text_key, 0);
    lv_obj_set_style_text_color(label, ui_colors.background, 0);
    lv_label_set_text_static(label, "Scan again");
    lv_obj_center(label);
    UI_NAME(label, "MainLabel");
}

static void show_view(view_t view)
{
    lv_obj_clean(s_screen);
    s_list = s_signal = NULL;
    s_shown_count = 0;
    s_view = view;

    if(view == VIEW_LIST) {
        /* Figma 58730:470 */
        s_list = ui_SettingsList_create_plain(s_screen, "Wi-Fi");
        lv_obj_add_event_cb(s_list, on_scroll_begin, LV_EVENT_SCROLL_BEGIN, NULL);
        return;
    }

    /* Figma 58730:460, 58730:533 */
    ui_SettingsTitle_create(s_screen, "Wi-Fi");

    if(view == VIEW_SCANNING) {
        /* Figma 58730:461, 58730:465, 58730:466 */
        s_signal = ui_WifiSignal_create(s_screen);
        lv_obj_set_pos(s_signal, 200, 92);
        ui_WifiSignal_set_level(s_signal, 1);
        s_since = lv_tick_get();
        UI_NAME(s_signal, "WifiSymbol");
        add_mascot(&ui_img_mascot2, 28, 104);
        add_message("Looking for\nnetworks...", 224, 2);
    }
    else {
        /* Figma 58730:534, 58730:535, 58730:536 */
        add_mascot(&ui_img_mascot4, 135, 50);
        add_message("I found no networks.\nI can only use\n2.4 GHz Wi-Fi.", 156, 3);
        add_scan_button();
    }
}

/* ---- Keeping up with what was found ---- */
static view_t view_for_found(void)
{
    /* A scan that nobody waits for leaves "no networks" as it is */
    if(s_found_count == 0) return s_scanning && s_view != VIEW_EMPTY ? VIEW_SCANNING : VIEW_EMPTY;
    if(!s_scanning || s_view == VIEW_LIST) return VIEW_LIST;
    for(int i = 0; i < s_found_count; i++) {
        if(s_found[i].in_range) return VIEW_LIST;
    }
    return VIEW_SCANNING;  /* Only saved networks that the first scan may still find */
}

/* A finger is on the screen. Whatever appeared under it now, such as a row in place of a button, would take its tap */
static bool touched(void)
{
    for(lv_indev_t * indev = lv_indev_get_next(NULL); indev; indev = lv_indev_get_next(indev)) {
        if(indev->proc.state == LV_INDEV_STATE_PRESSED) return true;
    }
    return false;
}

/* Nobody is using the list, so its rows may change */
static bool calm(void)
{
    /* A scroll goes on after the finger left: thrown, or snapping to a row */
    if(lv_obj_is_scrolling(s_list) || lv_anim_get(s_list, NULL)) return false;
    return lv_disp_get_inactive_time(NULL) >= QUIET_MS;
}

static void catch_up(void)
{
    if(!s_waiting || touched() || (s_view == VIEW_LIST && !calm())) return;
    s_waiting = false;
    const view_t view = view_for_found();
    if(view != s_view) show_view(view);
    if(view == VIEW_LIST) show_rows();
}

static void on_timer(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    catch_up();
    if(s_signal) ui_WifiSignal_set_level(s_signal, (uint8_t)(1 + lv_tick_elaps(s_since) / STEP_MS % 3));
    if(lv_tick_elaps(s_asked_at) >= SCAN_MS) {
        s_asked_at = lv_tick_get();
        ui_event_wifi_scan();
    }
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_screen = screen;
    LV_UNUSED(ROW_NAMES);  /* UI_NAME does nothing in normal firmware */
    s_found_count = 0;
    s_scanning = true;
    s_waiting = false;
    s_left_to_join = false;
    show_view(VIEW_SCANNING);
    s_timer = lv_timer_create(on_timer, 100, NULL);
    s_asked_at = lv_tick_get();
    ui_event_wifi_scan();
}

static void destroy(void)
{
    lv_timer_del(s_timer);
    s_come_back = s_left_to_join && s_list ? lv_obj_get_scroll_y(s_list) : 0;
}

void ui_WifiListScreen_set(const ui_wifi_network_t * networks, int count, bool scanning)
{
    if(!ui_is_open(&ui_WifiListScreen)) return;

    /* Saved and connected networks always have a row. The others get what is left, in their order */
    int kept = 0;
    for(int i = 0; i < count; i++) kept += networks[i].saved || networks[i].connected;
    int room = MOST_ROWS - kept;
    s_found_count = 0;
    for(int i = 0; i < count && s_found_count < MOST_ROWS; i++) {
        if(!networks[i].saved && !networks[i].connected && room-- <= 0) continue;
        s_found[s_found_count++] = networks[i];
    }
    s_scanning = scanning;
    s_waiting = true;
    catch_up();
}

const ui_screen_t ui_WifiListScreen = {
    .name = "WifiListScreen",
    .create = create,
    .destroy = destroy,
};
