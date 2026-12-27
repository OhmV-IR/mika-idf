// Stands in for ESP-IDF's pin driver in input_tests.cpp
#pragma once
#include <cstdint>

enum gpio_num_t { GPIO_NUM_0 = 0 };
enum gpio_mode_t { GPIO_MODE_DISABLE, GPIO_MODE_INPUT };
enum gpio_pullup_t { GPIO_PULLUP_DISABLE, GPIO_PULLUP_ENABLE };
enum gpio_pulldown_t { GPIO_PULLDOWN_DISABLE, GPIO_PULLDOWN_ENABLE };
enum gpio_int_type_t { GPIO_INTR_DISABLE };

struct gpio_config_t {
    uint64_t pin_bit_mask;
    gpio_mode_t mode;
    gpio_pullup_t pull_up_en;
    gpio_pulldown_t pull_down_en;
    gpio_int_type_t intr_type;
};

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;

esp_err_t gpio_config(const gpio_config_t* config);
int gpio_get_level(gpio_num_t pin);
