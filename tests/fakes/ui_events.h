// Stands in for main/ui/ui_events.h, without LVGL, in system_tests.cpp
#pragma once
#include <stdint.h>

void ui_event_set_brightness(int percent);
void ui_event_set_dim_after(int seconds);
void ui_event_set_off_after(int seconds);
void ui_event_measure_storage(void);
void ui_event_factory_reset(void);
void ui_event_todo_add(const char* text);
void ui_event_todo_edit(uint32_t id, const char* text);
void ui_event_todo_tick(uint32_t id, bool ticked);
void ui_event_todo_full(void);
