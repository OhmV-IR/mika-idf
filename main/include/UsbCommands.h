// For development: reads the commands that come in over USB, one per line, and passes each to the file it is for:
// WifiCommands.cpp, Screenshot.cpp or Bench.cpp. Only one task can read the port, so they share this one.
#pragma once
#include <functional>
#include <string>

bool UsbCommands_Start();

// Runs the work of a command on the UI task, and waits for it. For the task that runs the commands only
void UsbCommands_OnUi(const std::function<void()>& work);

// Waits for a line, such as the answer to a question. A secret one is not shown. For the task that runs the commands only
std::string UsbCommands_ReadLine(bool secret);

// For UiTask.cpp, which calls it after each Lvgl_Loop
void UsbCommands_RunOnUi();
