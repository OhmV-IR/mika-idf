// Stands in for main/ui/ui_events.h, without LVGL, in system_tests.cpp
#pragma once
#include <cstdint>

void ui_event_set_brightness(int percent);
void ui_event_set_dim_after(int seconds);
void ui_event_set_off_after(int seconds);
void ui_event_play_playlist(uint32_t playlist);
void ui_event_measure_storage(void);
void ui_event_factory_reset(void);
