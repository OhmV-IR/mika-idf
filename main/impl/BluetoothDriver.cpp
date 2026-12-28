#include "BluetoothDriver.h"

#include <atomic>
#include <cstdio>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "BluetoothLink.h"
#include "TCA9554PWR.h"

// On the header. Audio_PCM5101.h has the pins of the sound
static constexpr uart_port_t UART = UART_NUM_1;
static constexpr gpio_num_t TO_CHIP_PIN = GPIO_NUM_12;
static constexpr gpio_num_t FROM_CHIP_PIN = GPIO_NUM_13;
static constexpr uint8_t ENABLE_EXIO = EXIO_PIN7;  // Low keeps the chip in reset, which takes next to no power
static constexpr int BUFFER_BYTES = 512;           // About 45 ms of data

static std::atomic<bool> s_cut = false;  // For good

static void Turn_Off() {
    Set_EXIO(ENABLE_EXIO, Low);
    Mode_EXIO(ENABLE_EXIO, 0);
}

void BluetoothDriver_CutPower() {
    s_cut = true;
    Turn_Off();
}

static void Close() {
    Turn_Off();
    if (uart_is_driver_installed(UART)) {
        uart_driver_delete(UART);
    }
    gpio_set_direction(TO_CHIP_PIN, GPIO_MODE_DISABLE);  // Or it would power the chip through its input
    gpio_set_pull_mode(FROM_CHIP_PIN, GPIO_FLOATING);
}

bool BluetoothDriver_Turn(bool on) {
    if (!on) {
        Close();
        return true;
    }
    uart_config_t config = {};
    config.baud_rate = LINK_BAUD;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;
    if (uart_driver_install(UART, BUFFER_BYTES, 0, 0, nullptr, 0) != ESP_OK || uart_param_config(UART, &config) != ESP_OK ||
        uart_set_pin(UART, TO_CHIP_PIN, FROM_CHIP_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK) {
        printf("Bluetooth: the wires to the chip could not be set up\n");
        Close();
        return false;
    }
    gpio_set_pull_mode(FROM_CHIP_PIN, GPIO_PULLUP_ONLY);  // Quiet, also without a chip
    if (!s_cut) {
        Set_EXIO(ENABLE_EXIO, High);
        Mode_EXIO(ENABLE_EXIO, 0);
    }
    if (s_cut) {  // Perhaps just now
        Turn_Off();
    }
    return !s_cut;
}

size_t BluetoothDriver_Read(uint8_t* bytes, size_t most, uint32_t wait_ms) {
    if (!uart_is_driver_installed(UART)) {
        vTaskDelay(pdMS_TO_TICKS(wait_ms));
        return 0;
    }
    const int first = uart_read_bytes(UART, bytes, 1, pdMS_TO_TICKS(wait_ms));
    if (first <= 0) {
        return 0;
    }
    const int rest = uart_read_bytes(UART, bytes + 1, most - 1, 0);
    return 1 + static_cast<size_t>(rest > 0 ? rest : 0);
}

void BluetoothDriver_Write(const uint8_t* bytes, size_t count) {
    if (uart_is_driver_installed(UART)) {
        uart_write_bytes(UART, bytes, count);
    }
}
