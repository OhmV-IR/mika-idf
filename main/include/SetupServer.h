// The part of the Wi-Fi setup that uses the network. For SetupService.cpp only. tests/ has its own version.
#pragma once
#include <cstdint>
#include <string>

// Serves the page and leads phones to it, and passes its requests to SetupApi_Handle. False if it cannot.
bool SetupServer_Start();

// Returns once no request is being handled, within about 10 seconds.
void SetupServer_Stop();

// Where the page is on the device's own network, such as "http://192.168.4.1". Empty while that is off.
std::string SetupServer_Address();

int SetupServer_Phones();  // How many are on the device's own network

uint32_t SetupServer_Random();  // A number that cannot be guessed
