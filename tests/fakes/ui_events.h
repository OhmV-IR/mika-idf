// Stands in for main/ui/ui_events.h, without LVGL, in system_tests.cpp and timezone_tests.cpp
#pragma once
#include <cstddef>

#define UI_ZONE_REGIONS 7
typedef struct {
    bool automatic;
    int region, city;
    const char* found_city;
} ui_zone_choice_t;
const char* ui_event_zone_region(int region);
int ui_event_zone_count(int region);
const char* ui_event_zone_city(int region, int city);
void ui_event_zone_choice(ui_zone_choice_t* choice);
void ui_event_zone_time(int region, int city, char* text, size_t size);
void ui_event_set_zone(int region, int city);

typedef struct {
    int year, month, day;
    int hour, minute;
} ui_date_time_t;
bool ui_event_clock_now(ui_date_time_t* time);
void ui_event_set_time(const ui_date_time_t* time);
void ui_event_set_date(int year, int month, int day);
void ui_event_set_hour_24(bool on);

void ui_event_set_brightness(int percent);
void ui_event_set_dim_after(int seconds);
void ui_event_set_off_after(int seconds);
void ui_event_measure_storage(void);
void ui_event_factory_reset(void);
void ui_event_wifi_cancel(void);
bool ui_event_wifi_retry(void);
void ui_event_wifi_scan(void);
void ui_event_wifi_join(const char* name, const char* password);
bool ui_event_wifi_join_saved(const char* name);
