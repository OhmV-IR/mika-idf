// The part of the upload page that uses the network. For UploadService.cpp only. tests/ has its own version.
#pragma once
#include <cstdint>
#include <string>

// Serves the page, and passes its requests to UploadApi_Handle. False if it cannot.
bool UploadServer_Start();

// Also ends an upload that is going on, and returns once no request is being handled. Can take several seconds.
void UploadServer_Stop();

// Where to open the page, such as "http://192.168.1.20". Empty without a network.
std::string UploadServer_Address();

uint32_t UploadServer_Random();  // A number that cannot be guessed
