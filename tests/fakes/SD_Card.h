// Stands in for the real driver in system_tests.cpp and player_tests.cpp. It has nothing that could change a card
#pragma once
#include <cstdint>

enum SD_Result { SD_READY, SD_NO_CARD, SD_UNREADABLE, SD_DRIVER_ERROR };
SD_Result SD_GetUsage(uint64_t* used, uint64_t* total);
bool SD_IsAvailable();
SD_Result SD_Retry();
