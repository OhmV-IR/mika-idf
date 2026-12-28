#include "../ui.h"

#include <string.h>

#define BLINK_MS 600  /* How long the symbol is dark, and then pale, while looking for headphones */

/* The names that tools/ui_check and tools/bench know the rows by */
static const char * const ROW_NAMES[UI_HEADPHONES_MAX] = {
    "HeadphonesRow",     "HeadphonesRow #2",  "HeadphonesRow #3",  "HeadphonesRow #4",
    "HeadphonesRow #5",  "HeadphonesRow #6",  "HeadphonesRow #7",  "HeadphonesRow #8",
    "HeadphonesRow #9",  "HeadphonesRow #10", "HeadphonesRow #11", "HeadphonesRow #12",
    "HeadphonesRow #13", "HeadphonesRow #14", "HeadphonesRow #15", "HeadphonesRow #16",
};

typedef struct {
    ui_headphones_t items[UI_HEADPHONES_MAX];
    int count;
} headphones_t;

/* Both screens use all of these, because only one of them is open at a time.
 * Valid only while the screen is open */
static struct {
    headphones_t newest, shown;  /* What the rows show lags behind while the screen is touched */
} * s_headphones;                /* On the LVGL heap, because it is only needed for as long as that */
static bool s_waiting;           /* The newest are not shown yet */
static lv_obj_t * s_screen;
static lv_obj_t * s_list;        /* NULL without one */
static lv_obj_t * s_rows[UI_HEADPHONES_MAX];
static lv_obj_t * s_last_row;    /* Below those. May be NULL */
static lv_timer_t * s_timer;

static void open_lists(lv_obj_t * screen, lv_timer_cb_t on_timer)
{
    UI_NAME(screen, "Background");
    LV_UNUSED(ROW_NAMES);  /* UI_NAME does nothing in normal firmware */
    s_screen = screen;
    s_headphones = lv_mem_alloc(sizeof(*s_headphones));
    LV_ASSERT_MALLOC(s_headphones);
    lv_memset_00(s_headphones, sizeof(*s_headphones));
    s_list = s_last_row = NULL;
    s_waiting = false;
    s_timer = lv_timer_create(on_timer, 100, NULL);
}

static void close_lists(void)
{
    lv_timer_del(s_timer);
    lv_mem_free(s_headphones);
}

static void clean(void)
{
    lv_obj_clean(s_screen);
    s_list = s_last_row = NULL;
    s_headphones->shown.count = 0;
}

static void take(const ui_headphones_t * headphones, int count)
{
    headphones_t * const newest = &s_headphones->newest;
    newest->count = LV_MIN(count, UI_HEADPHONES_MAX);
    for(int i = 0; i < newest->count; i++) newest->items[i] = headphones[i];
    s_waiting = true;
}

static void add_mascot(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * mascot = lv_img_create(s_screen);
    lv_img_set_src(mascot, image);
    lv_obj_set_pos(mascot, x, y);
    UI_NAME(mascot, "Mascot");
}

/* ---- Rows. Figma: HeadphonesRow 58805:1300 ---- */
static void describe(int i, ui_detail_t * detail)
{
    const ui_headphones_t * headphones = &s_headphones->shown.items[i];
    detail->name = headphones->name;
    detail->icon = &ui_img_headphones;
    detail->icon_color = ui_colors.icon;
    detail->bin = lv_obj_get_child_cnt(s_rows[i]) > 0;
    if(headphones->connected && headphones->battery >= 0) {
        lv_snprintf(detail->text, sizeof(detail->text), "Connected, %d%%", headphones->battery);
        return;
    }
    lv_snprintf(detail->text, sizeof(detail->text), "%s",
                headphones->connected ? "Connected" : headphones->connecting ? "Connecting..."
                : headphones->paired ? "Saved" : "Tap to pair");
}

static void on_forget(lv_event_t * e)
{
    ui_event_headphones_forget(&s_headphones->shown.items[(intptr_t)lv_event_get_user_data(e)]);
}

/* Makes the rows again. The last one is left to the caller */
static void show_rows(const ui_details_t * type, bool with_bins)
{
    if(s_last_row) ui_SettingsList_remove(s_last_row);
    s_last_row = NULL;
    for(int i = s_headphones->shown.count - 1; i >= 0; i--) ui_SettingsList_remove(s_rows[i]);

    s_headphones->shown = s_headphones->newest;
    const int count = s_headphones->shown.count;
    if(count == 0) return;
    const int32_t first = (int32_t)lv_obj_get_index(ui_SettingsList_add_details(s_list, count, type));
    for(int i = 0; i < count; i++) {
        s_rows[i] = lv_obj_get_child(s_list, first + i);
        UI_NAME(s_rows[i], ROW_NAMES[i]);
        if(with_bins && s_headphones->shown.items[i].paired) {
            // NOLINTNEXTLINE(performance-no-int-to-ptr): only kept, never followed
            ui_SettingsRow_add_bin(s_rows[i], on_forget, (void *)(intptr_t)i);
        }
    }
}

/* ---- BluetoothDevicesScreen ---- */
static ui_bluetooth_t s_state, s_newest_state;
static bool s_empty;            /* Nothing is shown yet, so there is nothing under a finger either */
static bool s_left_by_row;      /* A row was tapped, and the list has not moved since */
static lv_coord_t s_come_back;  /* Where the list was when the screen closed for that */

static void on_switch(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_set_bluetooth(s_state == UI_BLUETOOTH_OFF);
}

static void on_known(int i)
{
    s_left_by_row = true;
    ui_event_headphones_connect(&s_headphones->shown.items[i]);
    ui_open(&ui_BluetoothStatusScreen);
}

static void on_add(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_BluetoothAddScreen);
}

static void on_scroll_begin(lv_event_t * e)
{
    LV_UNUSED(e);
    s_left_by_row = false;
}

static void show_state(void)
{
    static const char * const MESSAGES[] = {
        [UI_BLUETOOTH_OFF] = "Turn it on to use\nwireless headphones.",
        [UI_BLUETOOTH_STARTING] = "Starting...",
        [UI_BLUETOOTH_BROKEN] = "The Bluetooth chip\ndoes not answer.",
        [UI_BLUETOOTH_OTHER_FIRMWARE] = "The Bluetooth chip\nneeds new firmware.",
    };
    clean();
    s_state = s_newest_state;
    const bool has_rows = s_state == UI_BLUETOOTH_ON;
    lv_obj_t * list = (has_rows ? ui_SettingsList_create_plain : ui_SettingsList_create_fixed)(s_screen, "Bluetooth");
    lv_obj_t * row = ui_SettingsList_add_switch(list, &ui_img_bluetooth, "Bluetooth", on_switch, NULL);
    ui_SettingsRow_set_on(row, s_state != UI_BLUETOOTH_OFF);
    UI_NAME(row, "BluetoothRow");
    if(has_rows) {
        s_list = list;
        lv_obj_add_event_cb(s_list, on_scroll_begin, LV_EVENT_SCROLL_BEGIN, NULL);
        return;
    }
    add_mascot(&ui_img_mascot4, 135, 128);
    ui_add_message(s_screen, MESSAGES[s_state], 240);
}

static void show_known(void)
{
    static const ui_details_t ROWS = { .describe = describe, .tapped = on_known };
    const lv_coord_t scrolled = s_last_row ? lv_obj_get_scroll_y(s_list) : s_come_back;
    show_rows(&ROWS, true);
    s_last_row = ui_SettingsList_add_open(s_list, &ui_img_add, "Add headphones", NULL, on_add, NULL);
    UI_NAME(s_last_row, "AddRow");
    s_come_back = 0;
    ui_SettingsList_scroll_to(s_list, scrolled);
}

static void catch_up(void)
{
    if(!s_waiting || (ui_is_touched() && !s_empty)) return;
    if(s_empty || s_state != s_newest_state) show_state();
    else if(s_list && s_last_row && !ui_SettingsList_is_calm(s_list)) return;
    s_waiting = s_empty = false;
    if(s_list) show_known();
}

static void on_timer(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    catch_up();
}

static void create(lv_obj_t * screen)
{
    open_lists(screen, on_timer);
    s_left_by_row = false;
    s_newest_state = UI_BLUETOOTH_OFF;
    take(NULL, 0);
    s_empty = true;  /* ui_event_opened() follows at once, and tells what there really is */
}

static void destroy(void)
{
    s_come_back = s_left_by_row && s_list ? lv_obj_get_scroll_y(s_list) : 0;
    close_lists();
}

void ui_BluetoothDevicesScreen_set(ui_bluetooth_t state, const ui_headphones_t * headphones, int count)
{
    if(!ui_is_open(&ui_BluetoothDevicesScreen)) return;
    s_newest_state = state;
    take(headphones, count);
    catch_up();
}

const ui_screen_t ui_BluetoothDevicesScreen = {
    .name = "BluetoothDevicesScreen",
    .create = create,
    .destroy = destroy,
};

/* ---- BluetoothAddScreen ---- */
typedef enum { VIEW_SCANNING, VIEW_FOUND, VIEW_NONE } view_t;

static view_t s_view;
static bool s_scanning;
static bool s_stopped;       /* The screen goes back */
static bool s_connects;      /* What was tapped, which ends the scan */
static lv_obj_t * s_symbol;  /* While looking, and none are found yet */
static uint32_t s_since;     /* When it began to blink */

static void show_view(view_t view);

static void on_found(int i)
{
    s_connects = true;
    ui_event_headphones_connect(&s_headphones->shown.items[i]);
    ui_replace(&ui_BluetoothStatusScreen);  /* So that back leads to BluetoothDevicesScreen, where they are now */
}

static void on_scan_again(lv_event_t * e)
{
    LV_UNUSED(e);
    s_scanning = true;
    s_headphones->newest.count = 0;
    show_view(VIEW_SCANNING);  /* This deletes what was tapped */
    ui_event_headphones_scan(true);
}

static void show_view(view_t view)
{
    clean();
    s_symbol = NULL;
    s_view = view;
    if(view == VIEW_FOUND) {
        s_list = ui_SettingsList_create_plain(s_screen, "Bluetooth");
        return;
    }

    ui_SettingsTitle_create(s_screen, "Bluetooth");
    if(view == VIEW_SCANNING) {
        s_symbol = lv_img_create(s_screen);
        lv_img_set_src(s_symbol, &ui_img_bluetooth_large);
        lv_obj_set_style_img_recolor(s_symbol, ui_colors.icon, 0);
        lv_obj_set_style_img_recolor_opa(s_symbol, LV_OPA_COVER, 0);
        lv_obj_set_pos(s_symbol, 204, 92);
        s_since = lv_tick_get();
        UI_NAME(s_symbol, "BluetoothSymbol");
        add_mascot(&ui_img_mascot2, 28, 104);
        ui_add_message(s_screen, "Looking for headphones\nin pairing mode...", 224);
    }
    else {
        add_mascot(&ui_img_mascot4, 135, 50);
        ui_add_message(s_screen, "I found none.\nAre they in\npairing mode?", 156);
        ui_add_main_button(s_screen, "Scan again", 252, on_scan_again);
    }
}

static void show_found(void)
{
    static const ui_details_t ROWS = { .describe = describe, .tapped = on_found };
    const lv_coord_t scrolled = lv_obj_get_scroll_y(s_list);
    show_rows(&ROWS, false);
    if(s_scanning) {
        /* In the place of a row, so that it stays below them */
        s_last_row = ui_SettingsList_add_empty(s_list);
        lv_obj_remove_style(s_last_row, &ui_style_row, 0);
        lv_obj_clear_flag(s_last_row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(s_last_row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        ui_add_message(s_last_row, "Still looking...", 10);
        lv_obj_set_x(lv_obj_get_child(s_last_row, 0), -4);
    }
    else {
        s_last_row = ui_SettingsList_add_open(s_list, &ui_img_bluetooth, "Scan again", NULL, on_scan_again, NULL);
        UI_NAME(s_last_row, "ScanAgainRow");
    }
    ui_SettingsList_scroll_to(s_list, scrolled);
}

static void catch_up_found(void)
{
    if(!s_waiting || ui_is_touched()) return;
    if(s_view == VIEW_FOUND && !ui_SettingsList_is_calm(s_list) && s_last_row) return;
    s_waiting = false;
    const view_t view = s_headphones->newest.count > 0 ? VIEW_FOUND : s_scanning ? VIEW_SCANNING : VIEW_NONE;
    if(view != s_view) show_view(view);
    if(view == VIEW_FOUND) show_found();
}

static void on_add_timer(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    if(s_stopped) {
        if(ui_has_overlay()) return;  /* It would close that instead */
        ui_ignore_touch();            /* Or a finger that rests on the glass would press what comes in under it */
        ui_back();
        return;
    }
    catch_up_found();
    if(s_symbol) {
        const bool pale = lv_tick_elaps(s_since) / BLINK_MS % 2;
        lv_obj_set_style_img_recolor(s_symbol, pale ? ui_colors.accent : ui_colors.icon, 0);
    }
}

static void create_add(lv_obj_t * screen)
{
    open_lists(screen, on_add_timer);
    s_scanning = true;
    s_stopped = s_connects = false;
    show_view(VIEW_SCANNING);
    ui_event_headphones_scan(true);
}

static void destroy_add(void)
{
    if(!s_connects) ui_event_headphones_scan(false);
    close_lists();
}

void ui_BluetoothAddScreen_set(const ui_headphones_t * headphones, int count, bool scanning)
{
    if(!ui_is_open(&ui_BluetoothAddScreen)) return;
    s_scanning = scanning;
    take(headphones, count);
    catch_up_found();
}

void ui_BluetoothAddScreen_stopped(void)
{
    /* The timer goes back, because this may be called while the screen manager is busy opening a screen */
    if(ui_is_open(&ui_BluetoothAddScreen)) s_stopped = true;
}

const ui_screen_t ui_BluetoothAddScreen = {
    .name = "BluetoothAddScreen",
    .create = create_add,
    .destroy = destroy_add,
};
