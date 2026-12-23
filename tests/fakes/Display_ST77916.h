// Stands in for the real display in display_tests.cpp
#pragma once
#include <cstdint>

#define Backlight_MAX 4096

void Backlight_Init();
void Set_Backlight(uint32_t duty);
