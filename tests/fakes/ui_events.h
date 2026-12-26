// Stands in for main/ui/ui_events.h, without LVGL, in system_tests.cpp
#pragma once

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
