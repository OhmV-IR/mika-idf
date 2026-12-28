#include "SD_Card.h"
#include "TCA9554PWR.h"

#include "AlarmService.h"
#include "AudioService.h"
#include "AudioTest.h"
#include "BluetoothService.h"
#include "CalendarService.h"
#include "ClockService.h"
#include "CoverService.h"
#include "DisplayService.h"
#include "InputService.h"
#include "Messages.h"
#include "MoodService.h"
#include "LibraryService.h"
#include "MailboxService.h"
#include "PlayerService.h"
#include "PowerService.h"
#include "RadioService.h"
#include "Services.h"
#include "Settings.h"
#include "Storage.h"
#include "SystemService.h"
#include "TimeZoneService.h"
#include "TodoService.h"
#include "UiTask.h"
#include "UploadService.h"
#include "UsbCommands.h"
#include "WeatherService.h"
#include "WifiService.h"

// https://www.youtube.com/nishad2m8
// https://buymeacoffee.com/nishad2m8

extern "C" void esp_timer_impl_update_apb_freq(uint32_t apb_ticks_per_us) {
    static uint32_t last_apb_ticks_per_us = 0;
    if (apb_ticks_per_us != last_apb_ticks_per_us) {
        printf("esp_timer_impl_update_apb_freq: %lu MHz\n", (unsigned long)apb_ticks_per_us);
        last_apb_ticks_per_us = apb_ticks_per_us;
    }
    // Note: In ESP-IDF 5.1 for ESP32-S3 with SYSTIMER implementation, 
    // esp_timer uses XTAL (40MHz) by default, so APB frequency changes 
    // do not affect its timing. This stub satisfies the Arduino component link requirement.
}

static bool Board_Start()
{
    Flash_test();
    if (!I2C_Init()) {
        return false;
    }
    TCA9554PWR_Init(EXIO_BOARD_MODES);
    return true;
}

static bool SdCard_Start()
{
    SD_Result result = SD_Init();
    switch (result) {
        case SD_READY:
            break;
        case SD_NO_CARD:
            printf("No SD card\n");
            Message_Show("No SD card", "Put in a card to play music. The radio, alarms and to-dos still work.");
            break;
        case SD_UNREADABLE:
            printf("SD card is unreadable, a FAT32 card is needed\n");
            break;
        case SD_DRIVER_ERROR:
            printf("SD driver error\n");
            break;
    }
    return result == SD_READY;
}

// Started in this order. See "Adding a service" in docs/feature-design.md
static const Service SERVICES[] = {
    {"Board", Board_Start},      // The I2C bus and IO expander, used by most of the others
    {"Flash", Service_StartFlashTask},  // Before the services that save something
    {"Storage", Storage_Start},  // Before the services that load their data from it
    {"Settings", Settings_Start},  // Before the services that use them
    {"UI", Ui_Start},  // Draws WelcomeScreen, so before the backlight and before anything slow
    {"Display", Display_Start},  // Turns the backlight on, so after the display is set up
    {"Input", Input_Start},      // Uses the display, and comes before the SD card so that it works soon
    {"Power", Power_Start},
    {"Time zone", TimeZone_Start},  // Before the clock, so that its first time is already local
    {"Clock", Clock_Start},
    {"To-do", Todo_Start},  // Loads the list, and clears its ticks by the clock
    {"Mood", Mood_Start},   // Loads on which day it asked last
    {"Mailbox", Mailbox_Start},  // After the to-do list and the clock, which bring messages
    {"System", System_Start},
    {"SD card", SdCard_Start},   // Can take a few seconds
    {"Audio", Audio_Start},
#if CONFIG_AUDIO_TEST
    {"Audio test", AudioTest_Start},
#endif
    {"Wi-Fi", Wifi_Start},       // Needs much internal memory, so the others go first
    {"Radio", Radio_Start},
    {"Player", Player_Start},
    {"Alarms", Alarm_Start},     // After the clock and the sound that it uses
    {"Bluetooth", Bluetooth_Start},  // After the player, which its buttons use. Looks whether there is a chip
#if CONFIG_USB_COMMANDS
    {"USB commands", UsbCommands_Start},
#endif
    {"Covers", Cover_Start},
    {"Weather", Weather_Start},  // Asks once there is internet
    {"Calendar", Calendar_Start},  // Reads it once there is internet and the time is known
    {"Upload", Upload_Start},  // Off until something turns it on. Cleans up on the SD card
    {"Library", Library_Start},  // Last, so that the scan takes no memory from the start of the others
};

// setup() and loop() run on the UI task, see UiTask.h
void setup()
{
    // Initialize serial communication first for debugging
    Serial.begin(115200);
    delay(500); // Give serial time to initialize

    Services_Start(SERVICES, sizeof(SERVICES) / sizeof(SERVICES[0]));
    Ui_StartupDone();  // Wi-Fi may still be joining, and the library searching
    Service_LogMemory("after startup");
}

void loop()
{
    Ui_Loop();

    // Small delay to prevent watchdog timeouts
    vTaskDelay(pdMS_TO_TICKS(5));
}
