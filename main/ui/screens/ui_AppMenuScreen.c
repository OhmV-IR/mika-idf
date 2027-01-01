/* Figma: AppMenuScreen 58757:719 and 58757:720. The second page is a screen of its own, so it slides in like any other
 * and a swipe right goes back to the first. */
#include "../ui.h"

#define PER_PAGE 9
#define PAGES    2
#define SIZE     88  /* Of an entry. All of it takes touches */
#define PITCH    90

/* Every feature, in the order of the design */
static const ui_menu_entry_t ENTRIES[] = {
#if CONFIG_MIKA_MUSIC
    {"Playlists", "PlaylistsEntry", &ui_img_menu_playlists, &ui_PlaylistsScreen},
    {"Songs", "SongsEntry", &ui_img_menu_songs, &ui_LibraryScreen},
#endif
#if CONFIG_MIKA_COVER_FLOW
    {"Cover flow", "CoverFlowEntry", &ui_img_menu_cover_flow, &ui_CoverFlowScreen},
#endif
#if CONFIG_MIKA_RADIO
    {"Radio", "RadioEntry", &ui_img_menu_radio, &ui_RadioStationsScreen},
#endif
#if CONFIG_MIKA_UPLOAD
    {"Upload", "UploadEntry", &ui_img_menu_upload, &ui_UploadScreen},
#endif
#if CONFIG_MIKA_TODO
    {"To-do", "ToDoEntry", &ui_img_menu_todo, &ui_ToDoScreen},
#endif
#if CONFIG_MIKA_ALARMS
    {"Alarm", "AlarmEntry", &ui_img_menu_alarm, &ui_AlarmListScreen},
#endif
#if CONFIG_MIKA_TIMER
    {"Timer", "TimerEntry", &ui_img_menu_timer, &ui_TimerSetScreen},
#endif
    {"Settings", "SettingsEntry", &ui_img_menu_settings, &ui_SettingsScreen},
#if CONFIG_MIKA_MOOD
    {"Mood", "MoodEntry", &ui_img_menu_mood, &ui_MoodIntroScreen},
#endif
#if CONFIG_MIKA_MESSAGES
    {"Messages", "MessagesEntry", &ui_img_menu_messages, &ui_MessagesScreen},
#endif
#if CONFIG_MIKA_RELAX
    {"Relax", "RelaxEntry", &ui_img_menu_relax, &ui_RelaxStartScreen},
#endif
#if CONFIG_MIKA_COLOURS
    {"Colours", "ColoursEntry", &ui_img_menu_colours, &ui_ColorPickerScreen},
#endif
#if CONFIG_MIKA_WEATHER
    {"Weather", "WeatherEntry", &ui_img_menu_weather, &ui_WeatherScreen},
#endif
#if CONFIG_MIKA_CALENDAR
    {"Calendar", "CalendarEntry", &ui_img_menu_calendar, &ui_CalendarScreen},
#endif
};
#define ENTRY_COUNT ((int)(sizeof(ENTRIES) / sizeof(ENTRIES[0])))
_Static_assert(sizeof(ENTRIES) / sizeof(ENTRIES[0]) <= PER_PAGE * PAGES, "Another page is needed");

static const ui_menu_entry_t * s_entries = ENTRIES;
static int s_count = ENTRY_COUNT;
#if CONFIG_MIKA_MOOD
static bool s_mood_chosen;  /* Today has a mood */
#endif

#if CONFIG_MIKA_MESSAGES
static lv_obj_t * s_unread;  /* Valid only while a page is open. NULL if the page does not have the messages */
#endif

#ifdef UI_SIM
void ui_AppMenu_set_entries(const ui_menu_entry_t * entries, int count)
{
    s_entries = entries ? entries : ENTRIES;
    s_count = count ? LV_MIN(count, entries ? PER_PAGE * PAGES : ENTRY_COUNT) : ENTRY_COUNT;
}
#endif

void ui_AppMenu_button(void)
{
    if(ui_is_open(&ui_MessageDialog)) return;
#if CONFIG_MIKA_BATTERY
    if(ui_is_open(&ui_LowBatteryScreen)) return;
#endif
    ui_ignore_touch();  /* Or lifting a finger would press what slides in under it */
    if(!ui_is_open(&ui_AppMenuScreen) && !ui_is_open(&ui_AppMenuPage2)) {
        ui_open_over(&ui_AppMenuScreen, &UI_HOME);
    }
    else if(ui_has_overlay()) ui_back();  /* The menu is below it */
    else ui_open(&UI_HOME);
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

#if CONFIG_MIKA_MOOD
void ui_AppMenu_set_mood_chosen(bool chosen)
{
    s_mood_chosen = chosen;
}
#endif

static void open_entry(const ui_menu_entry_t * entry)
{
#if CONFIG_MIKA_MOOD
    if(entry->screen == &ui_MoodIntroScreen && s_mood_chosen) {
        ui_open(&ui_MoodChartScreen);
        return;
    }
#endif
    ui_open(entry->screen);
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

/* Where an entry is. Firmware with so few features that one page is enough has them in the middle of it */
static lv_point_t position(int place)
{
    const int column = place % 3, row = place / 3;
    lv_point_t at = {(lv_coord_t)(46 + PITCH * column), (lv_coord_t)(40 + PITCH * row)};
    if(s_count < PER_PAGE) {
        const int rows = (s_count + 2) / 3;
        const int in_row = LV_MIN(3, s_count - 3 * row);
        at.x = (lv_coord_t)(at.x + PITCH * (3 - in_row) / 2);
        at.y = (lv_coord_t)(at.y + PITCH * (3 - rows) / 2);
    }
    return at;
}

/* Figma 58757:714, AppMenuEntry */
static void add_entry(lv_obj_t * screen, const ui_menu_entry_t * entry, int place)
{
    const lv_point_t at = position(place);
    lv_obj_t * box = add_plain(screen, at.x, at.y, SIZE, SIZE);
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

#if CONFIG_MIKA_MESSAGES
/* Figma 58774:1053, on the corner of the messages' circle, with a ring in the background's colour around it. Hidden until
 * something is unread */
static void add_unread(lv_obj_t * screen, int place)
{
    const lv_point_t at = position(place);
    s_unread = add_plain(screen, (lv_coord_t)(at.x + 55), (lv_coord_t)(at.y - 4), 28, 28);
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
#endif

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
#if CONFIG_MIKA_MESSAGES
    s_unread = NULL;
#endif
    for(int i = page * PER_PAGE; i < LV_MIN(s_count, (page + 1) * PER_PAGE); i++) {
        add_entry(screen, &s_entries[i], i - page * PER_PAGE);
#if CONFIG_MIKA_MESSAGES
        if(s_entries[i].screen == &ui_MessagesScreen) add_unread(screen, i - page * PER_PAGE);
#endif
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
