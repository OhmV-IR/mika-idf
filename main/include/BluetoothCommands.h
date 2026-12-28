// For development: commands such as "bt scan", typed where the Wi-Fi commands are.
#pragma once
#include <string>

// Carries out the line if it starts with "bt". False if it is something else.
bool BluetoothCommands_Handle(const std::string& line);
