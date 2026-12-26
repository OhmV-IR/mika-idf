/**
 * The UI task: the only one that may call LVGL. It is Arduino's setup() and loop() task.
 * The one exception is the tick timer in LVGL_Driver.cpp: LVGL allows lv_tick_inc from anywhere.
 * Everything else reaches the screens by publishing events, which arrive in OnEvent in UiTask.cpp.
 */
#pragma once

// Starts the display, touch and LVGL.
bool Ui_Start();

// Handles waiting events, then lets LVGL work. Call it from loop(), or from a service's start that keeps the UI task
// waiting while something must show.
void Ui_Loop();
