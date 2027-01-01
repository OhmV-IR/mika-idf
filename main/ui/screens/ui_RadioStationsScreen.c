#include "../ui.h"

#include <stdlib.h>
#include <string.h>

typedef enum { VIEW_NONE, VIEW_LIST, VIEW_EMPTY, VIEW_NO_WIFI } view_t;

typedef char name_t[UI_STATION_NAME_LENGTH + 1];

/* Valid only while the screen is open */
static lv_obj_t * s_screen;
static lv_obj_t * s_list;     /* NULL in the other views */
static name_t * s_names;
static int s_count;
static view_t s_view;
static int s_playing;         /* The station that the radio is on, or -1 */
static bool s_connecting;

/* ---- The list ---- */
static void describe(int i, ui_detail_t * detail)
{
    const bool playing = i == s_playing;
    detail->name = s_names[i];
    detail->icon = playing ? &ui_img_playing : &ui_img_radio;
    detail->icon_color = playing ? ui_colors.text_blue : ui_colors.icon;
    if(playing) lv_snprintf(detail->text, sizeof(detail->text), "%s", s_connecting ? "Connecting..." : "Playing");
}

static void on_station(int i)
{
    if(ui_event_radio_play(i)) ui_open(&ui_NowPlayingScreen);
}

static void show_list(void)
{
    /* Figma 58756:667 and 58756:664 */
    static const ui_details_t ROWS = {.describe = describe, .tapped = on_station, .held = ui_event_radio_remove};
    static const char * const LAYERS[] = {"StationRow", "StationRow #2", "StationRow #3", "StationRow #4", "StationRow #5"};

    s_list = ui_SettingsList_create_plain(s_screen, "Radio");
    lv_obj_t * first = ui_SettingsList_add_details(s_list, s_count, &ROWS);
    for(int i = 0; i < LV_MIN(s_count, (int)(sizeof(LAYERS) / sizeof(LAYERS[0]))); i++) {
        lv_obj_t * row = lv_obj_get_child(s_list, (int32_t)lv_obj_get_index(first) + i);
        UI_NAME(row, LAYERS[i]);
        LV_UNUSED(row);
    }
    LV_UNUSED(LAYERS);
}

/* ---- The other views ---- */
#if CONFIG_MIKA_UPLOAD
static void on_add(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_UploadScreen);
}
#endif

static void on_join(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_WifiListScreen);
}

static lv_obj_t * add_picture(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * picture = lv_img_create(s_screen);
    lv_img_set_src(picture, image);
    lv_obj_set_pos(picture, x, y);
    return picture;
}

static lv_obj_t * add_icon(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y, lv_color_t color)
{
    lv_obj_t * icon = add_picture(image, x, y);
    lv_obj_set_style_img_recolor(icon, color, 0);
    lv_obj_set_style_img_recolor_opa(icon, LV_OPA_COVER, 0);
    return icon;
}

static void show_empty(void)
{
    /* Figma 58756:756 to 58756:760 */
    ui_SettingsTitle_create(s_screen, "Radio");
    lv_obj_t * mascot = add_picture(&ui_img_mascot4, 135, 50);
    UI_NAME(mascot, "Mascot");
    LV_UNUSED(mascot);
#if CONFIG_MIKA_UPLOAD
    ui_add_message(s_screen, "No stations yet.\nAdd them from\nthe upload page.", 156);
    ui_add_main_button(s_screen, "Add stations", 252, on_add);
#else
    ui_add_message(s_screen, "No stations left.\nA factory reset\nbrings them back.", 156);
#endif
}

static void show_no_wifi(void)
{
    /* Figma 58756:763 to 58756:772 */
    ui_SettingsTitle_create(s_screen, "Radio");
    lv_obj_t * mascot = add_picture(&ui_img_mascot4, 72, 60);
    UI_NAME(mascot, "Mascot");
    lv_obj_t * symbol = add_icon(&ui_img_wifi_large, 186, 62, ui_colors.icon);
    UI_NAME(symbol, "WifiSymbol");
    lv_obj_t * mark = add_icon(&ui_img_cross, 252, 120, ui_colors.error);
    UI_NAME(mark, "NoWifiMark");
    LV_UNUSED(mascot);
    LV_UNUSED(symbol);
    LV_UNUSED(mark);
    ui_add_message(s_screen, "The radio needs\nWi-Fi to play.", 174);
    ui_add_main_button(s_screen, "Join Wi-Fi", 248, on_join);
}

/* ---- What to show ---- */
static bool is_same(const char * const * names, int count)
{
    if(count != s_count) return false;
    for(int i = 0; i < count; i++) {
        if(strcmp(names[i], s_names[i]) != 0) return false;
    }
    return true;
}

static void keep(const char * const * names, int count)
{
    free(s_names);
    s_names = count ? malloc((size_t)count * sizeof(name_t)) : NULL;
    s_count = s_names ? count : 0;
    if(count && !s_names) UI_ERROR("No memory for %d stations", count);
    for(int i = 0; i < s_count; i++) lv_snprintf(s_names[i], sizeof(name_t), "%s", names[i]);
}

void ui_RadioStationsScreen_set(const char * const * names, int count, bool wifi)
{
    if(!ui_is_open(&ui_RadioStationsScreen)) return;
    count = LV_CLAMP(0, count, UI_STATIONS_MAX);
    const bool same = is_same(names, count);
    if(!same) keep(names, count);
    /* Without Wi-Fi nothing can be added either, because the upload page tries each address */
    const view_t view = !wifi ? VIEW_NO_WIFI : s_count ? VIEW_LIST : VIEW_EMPTY;
    if(view == s_view && (same || view != VIEW_LIST)) return;

    ui_ignore_touch();  /* Or it would press what only just appeared under it */
    const lv_coord_t scrolled = s_list ? lv_obj_get_scroll_y(s_list) : 0;
    lv_obj_clean(s_screen);
    s_list = NULL;
    s_view = view;
    if(view == VIEW_LIST) {
        show_list();
        ui_SettingsList_scroll_to(s_list, scrolled);
    }
    else if(view == VIEW_EMPTY) show_empty();
    else show_no_wifi();
}

void ui_RadioStationsScreen_set_playing(int station, bool connecting)
{
    if(!ui_is_open(&ui_RadioStationsScreen) || (station == s_playing && connecting == s_connecting)) return;
    s_playing = station;
    s_connecting = connecting;
    if(s_list) lv_obj_invalidate(s_list);
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_screen = screen;
    s_list = NULL;
    s_view = VIEW_NONE;
    s_playing = -1;
    s_connecting = false;
    ui_SettingsTitle_create(screen, "Radio");
}

static void destroy(void)
{
    free(s_names);
    s_names = NULL;
    s_count = 0;
}

const ui_screen_t ui_RadioStationsScreen = {
    .name = "RadioStationsScreen",
    .create = create,
    .destroy = destroy,
};
