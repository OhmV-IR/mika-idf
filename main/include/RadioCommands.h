// For development: commands such as "radio play 1", typed where the Wi-Fi commands are.
#pragma once
#include <string>

// Carries out the line if it starts with "radio". False if it is something else.
bool RadioCommands_Handle(const std::string& line);
