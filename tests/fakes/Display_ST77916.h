// Stands in for the real display in display_tests.cpp and ui_task_tests.cpp
#pragma once
#include <cstdint>

#define Backlight_MAX 4096

bool LCD_Init();
bool Backlight_Init();
void Set_Backlight(uint32_t duty);
