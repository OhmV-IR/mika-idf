// The pin that resets the touch chip, for touch_tests.cpp
#pragma once
#include <cstdint>

#include "I2C_Driver.h"

#define EXIO_PIN1 1
#define Low 0
#define High 1

inline void Set_EXIO(uint8_t, uint8_t) {}
