// Stands in for main/ui/ui_events.h, without LVGL, in system_tests.cpp
#pragma once

void ui_event_set_brightness(int percent);
void ui_event_set_dim_after(int seconds);
void ui_event_set_off_after(int seconds);
void ui_event_measure_storage(void);
void ui_event_factory_reset(void);
