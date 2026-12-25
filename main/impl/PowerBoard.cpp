#include "PowerBoard.h"

#include "BAT_Driver.h"
#include "SD_Card.h"

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_sleep.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static constexpr gpio_num_t BUTTON_PIN = GPIO_NUM_0;  // BOOT, pressed is low. See docs/hardware.md

void PowerBoard_Init() {
    BAT_Init();
}

float PowerBoard_BatteryVolts() {
    return BAT_Get_Volts();
}

bool PowerBoard_WokeByButton() {
    return esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0;
}

void PowerBoard_CloseSdCard() {
    SD_End();
}

void PowerBoard_DeepSleep() {
    esp_wifi_stop();  // Required before sleeping. Only returns an error if Wi-Fi never started

    gpio_set_direction(BUTTON_PIN, GPIO_MODE_INPUT);
    gpio_pullup_en(BUTTON_PIN);
    while (gpio_get_level(BUTTON_PIN) == 0) {
        PowerBoard_Wait(50);
    }
    // The pull-up of the sleeping chip, so that the pin cannot drift low and wake it
    rtc_gpio_pullup_en(BUTTON_PIN);
    rtc_gpio_pulldown_dis(BUTTON_PIN);
    esp_sleep_enable_ext0_wakeup(BUTTON_PIN, 0);
    esp_deep_sleep_start();  // The backlight goes off with the chip, because a resistor pulls its pin low
}

void PowerBoard_Wait(uint32_t ms) {
    vTaskDelay(pdMS_TO_TICKS(ms));
}
