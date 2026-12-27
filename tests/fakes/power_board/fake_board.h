// What PowerBoard.cpp uses of ESP-IDF and the board, for power_board_tests.cpp, which defines it
#pragma once
#include <cstdint>

enum gpio_num_t { GPIO_NUM_0 = 0 };
enum gpio_mode_t { GPIO_MODE_INPUT = 1 };
int gpio_set_direction(gpio_num_t pin, gpio_mode_t mode);
int gpio_pullup_en(gpio_num_t pin);
int gpio_get_level(gpio_num_t pin);
int rtc_gpio_deinit(gpio_num_t pin);
int rtc_gpio_pullup_en(gpio_num_t pin);
int rtc_gpio_pulldown_dis(gpio_num_t pin);

enum esp_sleep_wakeup_cause_t { ESP_SLEEP_WAKEUP_UNDEFINED, ESP_SLEEP_WAKEUP_EXT0 };
esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause();
int esp_sleep_enable_ext0_wakeup(gpio_num_t pin, int level);
[[noreturn]] void esp_deep_sleep_start();
int esp_wifi_stop();

#define pdMS_TO_TICKS(ms) (ms)
void vTaskDelay(uint32_t ticks);

void BAT_Init();
float BAT_Get_Volts();
void SD_End();
