/* Figma 58735:483, 58735:595 (regions), 58735:707, 58735:794, 58736:619 (cities) */
#include "../ui.h"

#include <string.h>

/* The rows of the regions, in order. A region has several times, so its row names a city: the chosen one, or this one */
typedef struct {
    const char * layer;  /* In Figma */
    const char * city;
} region_t;

static const region_t REGIONS[UI_ZONE_REGIONS] = {
    { "NorthAmericaRow", "New York" },
    { "SouthAmericaRow", "S\xC3\xA3o Paulo" },
    { "EuropeRow",       "London" },
    { "AfricaRow",       "Cairo" },
    { "AsiaRow",         "Tokyo" },
    { "AustraliaRow",    "Sydney" },
    { "PacificRow",      "Auckland" },
};

static int s_region;               /* Whose cities to show */
static lv_coord_t s_come_back = -1;  /* Where the regions were when one was opened. -1: show the choice */

static lv_obj_t * s_list;          /* Valid only while one of the two screens is open */

static int find_city(int region, const char * name)
{
    const int count = ui_event_zone_count(region);
    for(int i = 0; i < count; i++) {
        if(strcmp(ui_event_zone_city(region, i), name) == 0) return i;
    }
    return -1;
}

/* With the row above it at the top, so that the chosen one is in view. row is the first of the rows */
static void show_chosen(const lv_obj_t * row, int chosen)
{
    if(chosen < 1) return;
    const lv_obj_t * above = lv_obj_get_child(s_list, (int32_t)lv_obj_get_index(row) + chosen - 1);
    ui_SettingsList_scroll_to(s_list, lv_obj_get_style_y(above, 0));
}

/* ---- Regions ----
 * Row 0 is Automatic, and row 1 the first region. Without a way to find the zone, there is no Automatic */
#if CONFIG_MIKA_TIME_ZONE_LOOKUP
#define FIRST_REGION 1
#else
#define FIRST_REGION 0
#endif

static void describe_region(int i, ui_detail_t * detail)
{
    ui_zone_choice_t choice;
    ui_event_zone_choice(&choice);

    const int region = i - FIRST_REGION;
    int city = 0;
    const char * city_name;
    if(region < 0) {
        detail->name = "Automatic";
        detail->tick = choice.automatic;
        city_name = choice.found_city;
    }
    else {
        detail->name = ui_event_zone_region(region);
        detail->chevron = true;
        detail->tick = !choice.automatic && choice.region == region;
        city = detail->tick ? choice.city : find_city(region, REGIONS[region].city);
        city_name = ui_event_zone_city(region, city);
    }

    char time[16];
    ui_event_zone_time(region, city, time, sizeof(time));
    if(city_name) lv_snprintf(detail->text, sizeof(detail->text), "%s in %s", time, city_name);
    else lv_snprintf(detail->text, sizeof(detail->text), "%s", time);
}

static void on_region(int i)
{
    if(i < FIRST_REGION) {
        ui_event_set_zone(-1, -1);
        lv_obj_invalidate(s_list);
        return;
    }
    s_come_back = lv_obj_get_scroll_y(s_list);
    ui_TimezoneCitiesScreen_open(i - FIRST_REGION);
}

static void create(lv_obj_t * screen)
{
    static const ui_details_t ROWS = { .describe = describe_region, .tapped = on_region };

    s_list = ui_SettingsList_create(screen, "Time zone");
    lv_obj_t * first = ui_SettingsList_add_details(s_list, FIRST_REGION + UI_ZONE_REGIONS, &ROWS);
#if CONFIG_MIKA_TIME_ZONE_LOOKUP
    UI_NAME(first, "AutomaticRow");
#endif
    for(int i = 0; i < UI_ZONE_REGIONS; i++) {
        lv_obj_t * row = lv_obj_get_child(s_list, (int32_t)lv_obj_get_index(first) + FIRST_REGION + i);
        UI_NAME(row, REGIONS[i].layer);
        LV_UNUSED(row);
    }

    if(s_come_back >= 0) {
        ui_SettingsList_scroll_to(s_list, s_come_back);
    }
    else {
        ui_zone_choice_t choice;
        ui_event_zone_choice(&choice);
        if(!choice.automatic) show_chosen(first, choice.region + FIRST_REGION);
    }
    s_come_back = -1;
}

/* ---- Cities ---- */
static void describe_city(int i, ui_detail_t * detail)
{
    ui_zone_choice_t choice;
    ui_event_zone_choice(&choice);
    detail->name = ui_event_zone_city(s_region, i);
    detail->tick = !choice.automatic && choice.region == s_region && choice.city == i;
    ui_event_zone_time(s_region, i, detail->text, sizeof(detail->text));
}

static void on_city(int i)
{
    ui_event_set_zone(s_region, i);
    s_come_back = -1;  /* The regions show the new choice */
    ui_back();
}

#ifdef UI_SIM
static bool in_view(const lv_obj_t * obj)
{
    lv_area_t area;
    lv_obj_get_coords(obj, &area);
    return area.y2 >= 0 && area.y1 < LV_VER_RES;
}

/* For ui-check. The frames in Figma have a layer for what is in view and for nothing else, so this names no more: the
 * rows such as KualaLumpurRow, and the title and the mascot only while they are in view */
static void name_for_figma(int count, const lv_obj_t * first)
{
    static char names[8][32];  /* They must stay in memory */
    int named = 0;
    lv_obj_update_layout(s_list);
    for(int i = 0; i < count && named < 8; i++) {
        lv_obj_t * row = lv_obj_get_child(s_list, (int32_t)lv_obj_get_index(first) + i);
        if(!in_view(row)) continue;
        char * end = names[named];
        for(const char * letter = ui_event_zone_city(s_region, i); *letter && end < names[named] + 28; letter++) {
            if(*letter != ' ') *end++ = *letter;
        }
        memcpy(end, "Row", 4);
        UI_NAME(row, names[named++]);
    }
    for(int i = 0; i < 2; i++) {  /* The title and the mascot are the first two */
        lv_obj_t * other = lv_obj_get_child(s_list, i);
        if(!in_view(other)) UI_NAME(other, NULL);
    }
}
#endif

static void create_cities(lv_obj_t * screen)
{
    static const ui_details_t ROWS = { .describe = describe_city, .tapped = on_city };

    s_list = ui_SettingsList_create(screen, ui_event_zone_region(s_region));
    const int count = ui_event_zone_count(s_region);
    lv_obj_t * first = ui_SettingsList_add_details(s_list, count, &ROWS);
    if(!first) return;

    ui_zone_choice_t choice;
    ui_event_zone_choice(&choice);
    if(!choice.automatic && choice.region == s_region) show_chosen(first, choice.city);
#ifdef UI_SIM
    name_for_figma(count, first);
#endif
}

void ui_TimezoneCitiesScreen_open(int region)
{
    s_region = LV_CLAMP(0, region, UI_ZONE_REGIONS - 1);
    ui_open(&ui_TimezoneCitiesScreen);
}

void ui_TimezoneScreen_refresh(void)
{
    if(!ui_is_open(&ui_TimezoneScreen) && !ui_is_open(&ui_TimezoneCitiesScreen)) return;
    lv_obj_invalidate(s_list);
}

const ui_screen_t ui_TimezoneScreen = {
    .name = "TimezoneScreen",
    .create = create,
};

const ui_screen_t ui_TimezoneCitiesScreen = {
    .name = "TimezoneCitiesScreen",
    .create = create_cities,
};
