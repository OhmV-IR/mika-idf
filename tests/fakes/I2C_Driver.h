// Stands in for the real driver in clock_tests.cpp and touch_tests.cpp
#pragma once
#include <cstdint>
#include <cstdio>

typedef int esp_err_t;
#define ESP_OK 0

// Both return false on success
bool I2C_Read(uint8_t Driver_addr, uint8_t Reg_addr, uint8_t* Reg_data, uint32_t Length, bool report = true);
bool I2C_Write(uint8_t Driver_addr, uint8_t Reg_addr, const uint8_t* Reg_data, uint32_t Length);
