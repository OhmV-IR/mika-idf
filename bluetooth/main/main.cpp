#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "driver/uart.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "BluetoothLink.h"
#include "ChipLogic.h"
#include "MikaSound.h"
#include "PairedStore.h"
#include "Radio.h"

static constexpr uart_port_t UART = UART_NUM_2;
static constexpr int FROM_MIKA_PIN = 16;
static constexpr int TO_MIKA_PIN = 17;
static constexpr int UART_BUFFER = 512;
static constexpr uint32_t LOOK_EVERY_MS = 10;

static bool Uart_Start() {
    uart_config_t config = {};
    config.baud_rate = LINK_BAUD;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;
    return uart_driver_install(UART, UART_BUFFER, UART_BUFFER, 0, nullptr, 0) == ESP_OK &&
           uart_param_config(UART, &config) == ESP_OK &&
           uart_set_pin(UART, TO_MIKA_PIN, FROM_MIKA_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) == ESP_OK;
}

// For the log on the USB port of the board
static void Log(const LinkMessage& message, LinkStatus& last) {
    static const char* const STATES[] = {"idle", "connecting", "connected"};
    static const char* const FAILURES[] = {"none", "no answer", "not paired", "no music"};
    const auto* const status = std::get_if<LinkStatus>(&message);
    if (status == nullptr) {
        return;
    }
    if (status->state != last.state || status->failure != last.failure || status->sound != last.sound ||
        status->volume != last.volume || status->ran_empty != last.ran_empty || status->overflowed != last.overflowed) {
        printf("%s %s, sound %s, volume %u, failure: %s, ran empty %u times, overflowed %u times, longest gap %u ms, "
               "%lu Hz\n",
               STATES[status->state], Link_AddressText(status->address).c_str(), status->sound ? "on" : "off",
               status->volume, FAILURES[status->failure], status->ran_empty, status->overflowed, status->longest_gap,
               static_cast<unsigned long>(status->rate));
    }
    last = *status;
}

// Without a part that failed to start, nothing works. Mika sees that it is gone and tries again too
[[noreturn]] static void Give_Up(const char* what) {
    printf("%s did not start. Trying again\n", what);
    vTaskDelay(pdMS_TO_TICKS(2000));
    esp_restart();
}

extern "C" void app_main() {
    if (!PairedStore_Start()) {
        Give_Up("The storage");
    }
    if (!MikaSound_Start()) {  // Before Bluetooth, because it needs the biggest piece of memory
        Give_Up("The sound");
    }
    if (!Radio_Start()) {
        Give_Up("Bluetooth");
    }
    if (!Uart_Start()) {
        Give_Up("The connection to Mika");
    }

    const std::vector<PairedDevice> paired = PairedStore_Load();
    std::vector<BluetoothAddress> addresses;
    addresses.reserve(paired.size());
    for (const PairedDevice& device : paired) {
        addresses.push_back(device.address);
    }
    Radio_KeepOnly(addresses);

    ChipLogic logic(Radio_Get(), paired, static_cast<uint8_t>(esp_random()), PairedStore_Save,
                    ChipLogic::Clock::now());
    LinkReader reader;
    LinkStatus logged = {};
    esp_task_wdt_add(nullptr);  // The chip restarts if this loop hangs
    printf("Ready, %lu bytes of memory free\n", static_cast<unsigned long>(esp_get_free_heap_size()));
    while (true) {
        esp_task_wdt_reset();
        HeadphoneEvent event;
        uint32_t wait_ms = LOOK_EVERY_MS;
        while (Radio_Wait(&event, wait_ms)) {
            logic.Happened(event, ChipLogic::Clock::now());
            wait_ms = 0;
        }
        uint8_t bytes[64];
        int count = 0;
        while ((count = uart_read_bytes(UART, bytes, sizeof(bytes), 0)) > 0) {
            for (int i = 0; i < count; i++) {
                const std::optional<LinkMessage> message = reader.Add(bytes[i]);
                if (message.has_value()) {
                    logic.Received(*message, ChipLogic::Clock::now());
                }
            }
        }

        LinkStatus health = {};
        MikaSound_Health(&health);
        logic.SetHealth(health);
        std::vector<uint8_t> answer;
        for (const LinkMessage& message : logic.Update(ChipLogic::Clock::now())) {
            Link_Write(message, answer);
            Log(message, logged);
        }
        if (!answer.empty()) {
            uart_write_bytes(UART, answer.data(), answer.size());
        }
    }
}
