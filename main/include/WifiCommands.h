#pragma once
#include <string>

// For development: runs a command such as "wifi join <name>", for UsbCommands.cpp. Type "wifi" in `idf.py monitor` to see
// them all, which any command it does not know does too.
void WifiCommands_Run(const std::string& line);
