#include "../ui.h"

/* Every settings page: add yours here. The design has them in the order Wi-Fi, Bluetooth, Display, Sound, Clock, Messages,
 * Storage, About. */
static const ui_settings_page_t PAGES[] = {
#if CONFIG_MIKA_WIFI
    { "Wi-Fi",   "WifiRow",    &ui_img_wifi,    &ui_WifiListScreen },
#endif
#if CONFIG_MIKA_BLUETOOTH
    { "Bluetooth", "BluetoothRow", &ui_img_bluetooth, &ui_BluetoothDevicesScreen },  /* Not on every device */
#endif
    { "Display", "DisplayRow", &ui_img_display, &ui_DisplaySettingsScreen },
#if FEATURE_SOUND
    { "Sound",   "SoundRow",   &ui_img_sound,   &ui_SoundSettingsScreen },
#endif
    { "Clock",   "ClockRow",   &ui_img_clock,   &ui_ClockSettingsScreen },
#if CONFIG_MIKA_MESSAGES
    { "Messages", "MessagesRow", &ui_img_messages, &ui_MessagesSettingsScreen },
#elif CONFIG_MIKA_MOOD
    { "Mood",    "MoodRow",    &ui_img_messages, &ui_MessagesSettingsScreen },
#endif
    { "Storage", "StorageRow", &ui_img_storage, &ui_StorageScreen },
    { "About",   "AboutRow",   &ui_img_about,   &ui_AboutScreen },
};
#define PAGE_COUNT (sizeof(PAGES) / sizeof(PAGES[0]))

static const ui_settings_page_t * s_pages = PAGES;
static size_t s_page_count = PAGE_COUNT;

static lv_obj_t * s_list;       /* Valid only while the screen is open */
static lv_coord_t s_come_back;  /* Where the list was when a page was opened from it */
#if CONFIG_MIKA_BLUETOOTH
static lv_obj_t * s_bluetooth_row;
static bool s_has_bluetooth;    /* Kept while the screen is closed */
#endif

const ui_screen_t * ui_SettingsScreen_page(size_t i)
{
    return i < PAGE_COUNT ? PAGES[i].screen : NULL;
}

#ifdef UI_SIM
void ui_SettingsScreen_use_pages(const ui_settings_page_t * pages, size_t count)
{
    s_pages = pages ? pages : PAGES;
    s_page_count = pages ? count : PAGE_COUNT;
}
#endif

static void on_page(lv_event_t * e)
{
    const ui_settings_page_t * page = lv_event_get_user_data(e);
    s_come_back = lv_obj_get_scroll_y(s_list);
    ui_open(page->screen);
}

static void create(lv_obj_t * screen)
{
    /* Figma 58716:285, 58716:338, 58716:391 */
    s_list = ui_SettingsList_create(screen, "Settings");
#if CONFIG_MIKA_BLUETOOTH
    s_bluetooth_row = NULL;
#endif
    for(size_t i = 0; i < s_page_count; i++) {
        lv_obj_t * row = ui_SettingsList_add_open(s_list, s_pages[i].icon, s_pages[i].label, NULL, on_page,
                                                  (void *)&s_pages[i]);
        UI_NAME(row, s_pages[i].layer);
#if CONFIG_MIKA_BLUETOOTH
        if(s_pages[i].screen == &ui_BluetoothDevicesScreen) s_bluetooth_row = row;
#endif
        LV_UNUSED(row);
    }
#if CONFIG_MIKA_BLUETOOTH
    if(s_bluetooth_row) ui_SettingsRow_set_visible(s_bluetooth_row, s_has_bluetooth);
#endif
    ui_SettingsList_scroll_to(s_list, s_come_back);
    s_come_back = 0;
}

#if CONFIG_MIKA_BLUETOOTH
void ui_SettingsScreen_set_bluetooth(bool has_bluetooth)
{
    if(has_bluetooth == s_has_bluetooth) return;
    s_has_bluetooth = has_bluetooth;
    if(ui_is_open(&ui_SettingsScreen) && s_bluetooth_row) ui_SettingsRow_set_visible(s_bluetooth_row, has_bluetooth);
}
#endif

const ui_screen_t ui_SettingsScreen = {
    .name = "SettingsScreen",
    .create = create,
};
