// Stands in for the real driver in ui_task_tests.cpp
#pragma once
#include "ui.h"

void Lvgl_Init();
void Lvgl_Loop();
void Lvgl_Touchpad_Read(lv_indev_drv_t* driver, lv_indev_data_t* data);
