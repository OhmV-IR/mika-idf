// The little of Arduino that the touch driver uses, for touch_tests.cpp. The test decides what time it is, and gets
// what the driver prints
#pragma once
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <string>

using String = std::string;

#define ARDUINO_ISR_ATTR
#define IRAM_ATTR
#define INPUT_PULLUP 0
#define FALLING 0
#define pdMS_TO_TICKS(ms) (ms)

inline void pinMode(int, int) {}
inline void attachInterrupt(int, void (*)(), int) {}
inline void vTaskDelay(int) {}
inline void noInterrupts() {}
inline void interrupts() {}

uint32_t millis();

int Fake_Printf(const char* format, ...);
#define printf Fake_Printf
