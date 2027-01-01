#include "PowerBoard.h"

#include "BAT_Driver.h"
#include "BluetoothDriver.h"
#include "SD_Card.h"

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_sleep.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static constexpr gpio_num_t BUTTON_PIN = GPIO_NUM_0;  // BOOT, pressed is low. See docs/hardware.md

// How long a shutdown waits for the button to be let go
static constexpr uint32_t RELEASE_WAIT_MS = 10000;
static constexpr uint32_t RELEASE_POLL_MS = 50;

void PowerBoard_Init() {
    BAT_Init();
}

float PowerBoard_BatteryVolts() {
    return BAT_Get_Volts();
}

bool PowerBoard_WokeByButton() {
    return esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0;
}

#if CONFIG_MIKA_MUSIC
void PowerBoard_CloseSdCard() {
    SD_End();
}
#endif

void PowerBoard_DeepSleep() {
#if CONFIG_MIKA_WIFI
    esp_wifi_stop();  // Required before sleeping. Only returns an error if Wi-Fi never started
#endif
#if CONFIG_MIKA_BLUETOOTH
    BluetoothDriver_CutPower();  // The chip on the header would go on and empty the battery
#endif

    // After a button wake, the pin still belongs to the RTC controller, and reading it as a GPIO gives 0 until this
    rtc_gpio_deinit(BUTTON_PIN);
    gpio_set_direction(BUTTON_PIN, GPIO_MODE_INPUT);
    gpio_pullup_en(BUTTON_PIN);
    for (uint32_t waited = 0; gpio_get_level(BUTTON_PIN) == 0 && waited < RELEASE_WAIT_MS; waited += RELEASE_POLL_MS) {
        PowerBoard_Wait(RELEASE_POLL_MS);
    }

    // A button that still reads low does not wake it, or it would wake at once, over and over, until the battery is
    // flat. Then only the slide switch or RESET starts it again
    if (gpio_get_level(BUTTON_PIN) != 0) {
        // The pull-up of the sleeping chip, so that the pin cannot drift low and wake it
        rtc_gpio_pullup_en(BUTTON_PIN);
        rtc_gpio_pulldown_dis(BUTTON_PIN);
        esp_sleep_enable_ext0_wakeup(BUTTON_PIN, 0);
    }
    esp_deep_sleep_start();  // The backlight goes off with the chip, because a resistor pulls its pin low
}

void PowerBoard_Wait(uint32_t ms) {
    vTaskDelay(pdMS_TO_TICKS(ms));
}
