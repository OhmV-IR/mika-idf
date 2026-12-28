/* Figma: AppMenuScreen 58757:719 and 58757:720. The second page is a screen of its own, so it slides in like any other
 * and a swipe right goes back to the first. */
#include "../ui.h"

#define PER_PAGE 9
#define PAGES    2
#define SIZE     88  /* Of an entry. All of it takes touches */
#define PITCH    90

/* Every feature that exists, in the order of the design */
static const ui_menu_entry_t ENTRIES[] = {
    {"Playlists", "PlaylistsEntry", &ui_img_menu_playlists, &ui_PlaylistsScreen},
    {"Songs", "SongsEntry", &ui_img_menu_songs, &ui_LibraryScreen},
    {"Cover flow", "CoverFlowEntry", &ui_img_menu_cover_flow, &ui_CoverFlowScreen},
    {"Radio", "RadioEntry", &ui_img_menu_radio, &ui_RadioStationsScreen},
    {"Upload", "UploadEntry", &ui_img_menu_upload, &ui_UploadScreen},
    {"To-do", "ToDoEntry", &ui_img_menu_todo, &ui_ToDoScreen},
    {"Alarm", "AlarmEntry", &ui_img_menu_alarm, &ui_AlarmListScreen},
    {"Timer", "TimerEntry", &ui_img_menu_timer, &ui_TimerSetScreen},
    {"Settings", "SettingsEntry", &ui_img_menu_settings, &ui_SettingsScreen},
    {"Mood", "MoodEntry", &ui_img_menu_mood, &ui_MoodIntroScreen},
    {"Messages", "MessagesEntry", &ui_img_menu_messages, &ui_MessagesScreen},
    {"Relax", "RelaxEntry", &ui_img_menu_relax, &ui_RelaxStartScreen},
    {"Colours", "ColoursEntry", &ui_img_menu_colours, &ui_ColorPickerScreen},
    {"Weather", "WeatherEntry", &ui_img_menu_weather, &ui_WeatherScreen},
    {"Calendar", "CalendarEntry", &ui_img_menu_calendar, &ui_CalendarScreen},
};
#define ENTRY_COUNT ((int)(sizeof(ENTRIES) / sizeof(ENTRIES[0])))
_Static_assert(sizeof(ENTRIES) / sizeof(ENTRIES[0]) <= PER_PAGE * PAGES, "Another page is needed");

static const ui_menu_entry_t * s_entries = ENTRIES;
static int s_count = ENTRY_COUNT;
static bool s_mood_chosen;  /* Today has a mood */

static lv_obj_t * s_unread;  /* Valid only while a page is open. NULL if the page does not have the messages */

#ifdef UI_SIM
void ui_AppMenu_set_entries(const ui_menu_entry_t * entries, int count)
{
    s_entries = entries ? entries : ENTRIES;
    s_count = count ? LV_MIN(count, entries ? PER_PAGE * PAGES : ENTRY_COUNT) : ENTRY_COUNT;
}
#endif

void ui_AppMenu_button(void)
{
    if(ui_is_open(&ui_MessageDialog) || ui_is_open(&ui_LowBatteryScreen)) return;
    ui_ignore_touch();  /* Or lifting a finger would press what slides in under it */
    if(!ui_is_open(&ui_AppMenuScreen) && !ui_is_open(&ui_AppMenuPage2)) {
        ui_open_over(&ui_AppMenuScreen, &ui_NowPlayingScreen);
    }
    else if(ui_has_overlay()) ui_back();  /* The menu is below it */
    else ui_open(&ui_NowPlayingScreen);
}

static lv_obj_t * add_plain(lv_obj_t * parent, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, height);
    return obj;
}

void ui_AppMenu_set_mood_chosen(bool chosen)
{
    s_mood_chosen = chosen;
}

static void open_entry(const ui_menu_entry_t * entry)
{
    const bool answered = entry->screen == &ui_MoodIntroScreen && s_mood_chosen;
    ui_open(answered ? &ui_MoodChartScreen : entry->screen);
}

static void on_entry(lv_event_t * e)
{
    lv_obj_t * circle = lv_obj_get_child(lv_event_get_current_target(e), 0);
    switch(lv_event_get_code(e)) {
        case LV_EVENT_PRESSED:
            lv_obj_add_state(circle, LV_STATE_PRESSED);
            break;
        case LV_EVENT_RELEASED:
        case LV_EVENT_PRESS_LOST:
            lv_obj_clear_state(circle, LV_STATE_PRESSED);
            break;
        case LV_EVENT_CLICKED:
            open_entry(lv_event_get_user_data(e));  /* This screen is gone now */
            break;
        default:
            break;
    }
}

/* Figma 58757:714, AppMenuEntry */
static void add_entry(lv_obj_t * screen, const ui_menu_entry_t * entry, int place)
{
    lv_obj_t * box = add_plain(screen, (lv_coord_t)(46 + PITCH * (place % 3)), (lv_coord_t)(40 + PITCH * (place / 3)),
                               SIZE, SIZE);
    lv_obj_add_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(box, on_entry, LV_EVENT_ALL, (void *)entry);
    UI_NAME(box, entry->layer);

    lv_obj_t * circle = add_plain(box, 12, 0, 64, 64);
    lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(circle, ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_color(circle, ui_colors.accent_mid, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(circle, LV_OPA_COVER, 0);

    lv_obj_t * icon = lv_img_create(circle);
    lv_img_set_src(icon, entry->icon);
    lv_obj_set_pos(icon, 16, 16);
    lv_obj_set_style_img_recolor(icon, ui_colors.text_blue, 0);
    lv_obj_set_style_img_recolor_opa(icon, LV_OPA_COVER, 0);

    lv_obj_t * name = lv_label_create(box);
    lv_obj_add_style(name, &ui_style_text_label, 0);
    lv_obj_add_style(name, &ui_style_text_black, 0);
    lv_obj_set_style_text_font(name, &ui_font_mogra_15, 0);
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(name, entry->name);
    lv_obj_set_pos(name, 0, 63);
    lv_obj_set_width(name, SIZE);
}

/* Figma 58774:1053, on the corner of the messages' circle, with a ring in the background's colour around it. Hidden until
 * something is unread */
static void add_unread(lv_obj_t * screen, int place)
{
    s_unread = add_plain(screen, (lv_coord_t)(101 + PITCH * (place % 3)), (lv_coord_t)(36 + PITCH * (place / 3)), 28, 28);
    lv_obj_t * circle = add_plain(s_unread, 2, 2, 24, 24);
    lv_obj_t * const round[] = {s_unread, circle};
    for(int i = 0; i < 2; i++) {
        lv_obj_set_style_radius(round[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(round[i], i == 0 ? ui_colors.background : ui_colors.text_blue, 0);
        lv_obj_set_style_bg_opa(round[i], LV_OPA_COVER, 0);
    }
    lv_obj_add_flag(s_unread, LV_OBJ_FLAG_HIDDEN);

    /* Figma 58774:1054 */
    lv_obj_t * number = ui_add_text(circle, &ui_style_text_label, "", 0, 3, 24, 18);
    lv_obj_set_style_text_font(number, &ui_font_mogra_15, 0);
    lv_obj_set_style_text_color(number, ui_colors.background, 0);
    lv_obj_set_style_text_align(number, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(number, 24);
}

void ui_AppMenu_set_unread(int count)
{
    if(!(ui_is_open(&ui_AppMenuScreen) || ui_is_open(&ui_AppMenuPage2)) || !s_unread) return;
    if(count <= 0) {
        lv_obj_add_flag(s_unread, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_t * circle = lv_obj_get_child(s_unread, 0);
    lv_obj_t * number = lv_obj_get_child(circle, 0);
    lv_label_set_text_fmt(lv_obj_get_child(number, 0), "%d", count);
    if(!lv_obj_has_flag(s_unread, LV_OBJ_FLAG_HIDDEN)) return;
    lv_obj_clear_flag(s_unread, LV_OBJ_FLAG_HIDDEN);
    UI_NAME(circle, "UnreadCount");
    UI_NAME(number, "UnreadNumber");
}

/* Figma 58757:776, PageDots. page counts from 0 */
static void add_dots(lv_obj_t * screen, int page)
{
    lv_obj_t * dots = add_plain(screen, 168, 322, 24, 8);
    UI_NAME(dots, "PageDots");
    for(int i = 0; i < PAGES; i++) {
        lv_obj_t * dot = add_plain(dots, (lv_coord_t)(16 * i), 0, 8, 8);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, i == page ? ui_colors.text_blue : ui_colors.accent, 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    }
}

static void create(lv_obj_t * screen, int page)
{
    UI_NAME(screen, "Background");
    s_unread = NULL;
    for(int i = page * PER_PAGE; i < LV_MIN(s_count, (page + 1) * PER_PAGE); i++) {
        add_entry(screen, &s_entries[i], i - page * PER_PAGE);
        if(s_entries[i].screen == &ui_MessagesScreen) add_unread(screen, i - page * PER_PAGE);
    }
    if(s_count > PER_PAGE) add_dots(screen, page);
}

static void create_first(lv_obj_t * screen)
{
    create(screen, 0);
}

static void create_second(lv_obj_t * screen)
{
    create(screen, 1);
}

static bool swipe_first(lv_dir_t direction)
{
    if(direction != LV_DIR_LEFT || s_count <= PER_PAGE) return false;
    ui_open(&ui_AppMenuPage2);
    return true;
}

const ui_screen_t ui_AppMenuScreen = {
    .name = "AppMenuScreen",
    .create = create_first,
    .swipe = swipe_first,
};

const ui_screen_t ui_AppMenuPage2 = {
    .name = "AppMenuPage2",
    .create = create_second,
};
