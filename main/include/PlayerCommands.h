// For development, until the player has its screens: commands such as "music play 1 3", typed where the Wi-Fi commands
// are.
#pragma once
#include <string>

// Carries out the line if it starts with "music". False if it is something else.
bool PlayerCommands_Handle(const std::string& line);
