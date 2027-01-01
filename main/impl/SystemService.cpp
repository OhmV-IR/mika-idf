#include "SystemService.h"

#include <atomic>

#include "BluetoothService.h"
#include "Events.h"
#include "Messages.h"
#include "SD_Card.h"
#include "Services.h"
#include "Settings.h"
#include "Storage.h"
#include "WifiService.h"

#include "esp_system.h"

static EventInbox s_inbox("System", {EVENT_MEASURE_STORAGE, EVENT_FACTORY_RESET, EVENT_ANSWER});

#if CONFIG_MIKA_MUSIC
static std::atomic<bool> s_leaving_card = false;
static std::atomic<bool> s_measuring_card = false;

static CardState Card_State(SD_Result result) {
    switch (result) {
        case SD_READY:
            return STORAGE_CARD_READY;
        case SD_NO_CARD:
            return STORAGE_CARD_NONE;
        case SD_UNREADABLE:
            return STORAGE_CARD_UNREADABLE;
        default:
            return STORAGE_CARD_UNKNOWN;
    }
}
#endif

static void Measure_Storage() {
    Event event = {EVENT_STORAGE, {}};
    StorageState& storage = event.storage;
    storage = {};

#if CONFIG_MIKA_MUSIC
    uint64_t card_used = 0;
    uint64_t card_total = 0;
    s_measuring_card = true;  // Before the check, so that System_HasLeftCard cannot miss it
    storage.card = s_leaving_card ? STORAGE_CARD_UNKNOWN : Card_State(SD_GetUsage(&card_used, &card_total));
    s_measuring_card = false;
    if (storage.card == STORAGE_CARD_READY) {
        storage.card_used_kb = (uint32_t)(card_used / 1024);
        storage.card_free_kb = (uint32_t)((card_total - card_used) / 1024);
    }
#else
    storage.card = STORAGE_CARD_UNKNOWN;
#endif

    size_t used = 0;
    size_t total = 0;
    storage.internal_ready = Storage_GetUsage(&used, &total);
    if (storage.internal_ready) {
        storage.internal_used_kb = (uint32_t)(used / 1024);
        storage.internal_free_kb = (uint32_t)((total - used) / 1024);
    }
    Events_Publish(event);
}

// A reset only counts once it is in flash: until then a power cut brings back the old values, passwords included
static bool Erase_Settings() {
    Settings_Reset();
    return Settings_Save();
}

// Returns only if something failed. A power cut at any moment leaves a device that works, with some of its data erased.
// Never touches the SD card
static void Erase_Everything() {
    if (!Erase_Settings()) {
        Message_Show("Reset failed", "Old settings and Wi-Fi may return on restart. Alarms and to-dos are kept. Try again.");
        return;
    }
    if (!Storage_Erase()) {
        Message_Show("Reset not finished", "Your settings are erased, but maybe not your alarms and to-dos. Please try again.");
        return;
    }
    // Again, because that took a while, and something may have changed a setting in the meantime. This time so that nothing
    // can be read from the chip any more, which also closes NVS for everybody, so it comes last
    if (!Settings_EraseFlash()) {
        Message_Show("Reset not finished", "Your alarms and to-dos are erased, but maybe not all settings. Please try again.");
        return;
    }
    esp_restart();
}

static void Factory_Reset() {
    printf("Factory reset\n");
#if CONFIG_MIKA_BLUETOOTH
    if (!Bluetooth_ForgetAll()) {  // Kept by another chip, so it needs one that works
        Message_Show("Headphones not erased", "The Bluetooth chip did not answer. It may still know your headphones.");
    }
#endif
#if CONFIG_MIKA_WIFI
    Wifi_ForgetAll();  // Before the settings, or a network that is being joined could be saved after they were erased
#endif
    Erase_Everything();
#if CONFIG_MIKA_WIFI
    Wifi_ForgetAll();  // The device goes on, so forget one that was joined in the meantime
#endif
}

static void System_Run() {
    uint32_t question = 0;  // The one about the reset. No question has the number 0
    while (true) {
        Event event;
        s_inbox.Receive(&event, EVENT_WAIT_FOREVER);
        switch (event.type) {
            case EVENT_MEASURE_STORAGE:
                Measure_Storage();
                break;
            case EVENT_FACTORY_RESET:
                question = Message_Ask("Factory reset?",
                                       "This erases your settings, Wi-Fi, alarms and to-dos. Music on the SD card stays.",
                                       "Erase", "Cancel");
                break;
            case EVENT_ANSWER:
                if (question != 0 && event.answer.question == question) {
                    question = 0;
                    if (event.answer.confirmed) {
                        Factory_Reset();
                    }
                }
                break;
            default:
                break;
        }
    }
}

#if CONFIG_MIKA_MUSIC
void System_LeaveCard() {
    s_leaving_card = true;
}

bool System_HasLeftCard() {
    return s_leaving_card && !s_measuring_card;
}
#endif

bool System_Start() {
    // The deepest calls are those of LittleFS while measuring, when a failed read is logged: at most 4.9 KB according to the
    // compiled code. The default of 4096 is too small, and the 8192 of Storage.h are for saving, which is not done here
    return Service_StartTask("System", System_Run, 6144);
}
