#include "UsbCommands.h"

#include "sdkconfig.h"

#if CONFIG_USB_COMMANDS
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "driver/usb_serial_jtag.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "Bench.h"
#include "Screenshot.h"
#include "Services.h"
#include "WifiCommands.h"

#if CONFIG_BENCH
static constexpr size_t LONGEST_LINE = 400;      // Files arrive in pieces
static constexpr uint32_t STACK_BYTES = 8192;     // For user data, see Storage.h
static constexpr TickType_t IDLE_TICKS = pdMS_TO_TICKS(20);  // Between calls to Idle
#else
static constexpr size_t LONGEST_LINE = 100;
static constexpr uint32_t STACK_BYTES = 4096;
static constexpr TickType_t IDLE_TICKS = portMAX_DELAY;
#endif

static std::atomic<const std::function<void()>*> s_ui_work;
static SemaphoreHandle_t s_ui_done;

static void Idle() {
#if CONFIG_BENCH
    Bench_SendEvents();
#endif
}

void UsbCommands_OnUi(const std::function<void()>& work) {
    s_ui_work = &work;
    while (xSemaphoreTake(s_ui_done, IDLE_TICKS) != pdTRUE) {
        Idle();
    }
}

void UsbCommands_RunOnUi() {
    const std::function<void()>* const work = s_ui_work.exchange(nullptr);
    if (work != nullptr) {
        (*work)();
        xSemaphoreGive(s_ui_done);
    }
}

// The monitor does not show what is typed, so this does, except for a password: the output is a log
std::string UsbCommands_ReadLine(bool secret) {
    static char previous = 0;
    std::string line;
    while (true) {
        char letter = 0;
        if (usb_serial_jtag_read_bytes(&letter, 1, IDLE_TICKS) != 1) {
            Idle();
            continue;
        }
        const bool same_end = previous == '\r' && letter == '\n';  // Some terminals end a line with both
        previous = letter;
        if (same_end) {
            continue;
        }
        if (letter == '\r' || letter == '\n') {
            if (secret || line[0] != '#') {  // Requests to Bench.cpp come from a program
                printf("\n");
            }
            return line;
        }
        if (letter == '\b' || letter == 0x7F) {
            if (!line.empty()) {
                line.pop_back();
                printf("%s", secret ? "" : "\b \b");
            }
        } else if (line.size() < LONGEST_LINE) {
            line.push_back(letter);
            if (!secret && line[0] != '#') {
                putchar(letter);
            }
        }
        fflush(stdout);
    }
}

static void Run(const std::string& line) {
#if CONFIG_BENCH
    if (line[0] == '#') {
        Bench_Run(line);
        return;
    }
#endif
#if CONFIG_UI_SCREENSHOT
    bool done = false;
    UsbCommands_OnUi([&] { done = Screenshot_Command(line.c_str()); });
    if (done) {
        return;
    }
#endif
#if CONFIG_WIFI_COMMANDS
    WifiCommands_Run(line);
#endif
}

static void Commands_Run() {
    while (true) {
        const std::string line = UsbCommands_ReadLine(false);
        if (!line.empty()) {
            Run(line);
        }
    }
}

bool UsbCommands_Start() {
    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
#if CONFIG_UI_SCREENSHOT
    config.tx_buffer_size = 4096;
#endif
#if CONFIG_BENCH
    config.rx_buffer_size = 1024;
#endif
    if (!usb_serial_jtag_is_driver_installed() && usb_serial_jtag_driver_install(&config) != ESP_OK) {
        return false;
    }
    s_ui_done = xSemaphoreCreateBinary();
    return s_ui_done != nullptr && Service_StartTask("USB commands", Commands_Run, STACK_BYTES);
}
#endif
