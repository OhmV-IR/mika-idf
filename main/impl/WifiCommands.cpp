#include "WifiCommands.h"

#include "sdkconfig.h"

#if CONFIG_WIFI_COMMANDS
#include <cstdint>
#include <cstdio>
#include <string>

#include "driver/usb_serial_jtag.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "Services.h"
#include "UploadService.h"
#include "WifiService.h"

static constexpr size_t LONGEST_LINE = 100;
static constexpr uint32_t SCAN_WAIT_MS = 30000;  // A scan waits while a network is being joined

static EventInbox s_inbox("Wi-Fi commands", {EVENT_WIFI_LIST});

// Waits for a line. The monitor does not show what is typed, so this does, except for a password: the output is a log
static std::string Read_Line(bool secret) {
    static char previous = 0;
    std::string line;
    while (true) {
        char letter = 0;
        if (usb_serial_jtag_read_bytes(&letter, 1, portMAX_DELAY) != 1) {
            continue;
        }
        const bool same_end = previous == '\r' && letter == '\n';  // Some terminals end a line with both
        previous = letter;
        if (same_end) {
            continue;
        }
        if (letter == '\r' || letter == '\n') {
            printf("\n");
            return line;
        }
        if (letter == '\b' || letter == 0x7F) {
            if (!line.empty()) {
                line.pop_back();
                printf("%s", secret ? "" : "\b \b");
            }
        } else if (line.size() < LONGEST_LINE) {
            line.push_back(letter);
            if (!secret) {
                putchar(letter);
            }
        }
        fflush(stdout);
    }
}

static void Print_Networks() {
    static const char* const SECURITY[] = {"open", "password", "not supported"};
    for (const WifiListItem& network : Wifi_Networks()) {
        printf("  %u/3  %-32s  %s%s%s%s\n", (unsigned)network.level, network.name.c_str(), SECURITY[network.security],
               network.saved ? ", saved" : "", network.connected ? ", connected" : "",
               network.in_range ? "" : ", out of range");
    }
}

static void Scan() {
    Event event;
    while (s_inbox.Receive(&event, 0)) {
        // Of an earlier scan
    }
    Wifi_Scan();
    while (s_inbox.Receive(&event, SCAN_WAIT_MS)) {
        if (!event.wifi_list.scanning) {
            Print_Networks();
            return;
        }
    }
    printf("The scan did not finish\n");
}

static void Join(const std::string& name) {
    printf("Password for %s, which is not shown (only Enter if it has none):\n", name.c_str());
    Wifi_Join(name, Read_Line(true));
}

static void Print_Upload() {
    const UploadInfo info = Upload_Info();
    switch (info.status.state) {
        case UPLOAD_OFF:
            printf("Uploads are off\n");
            return;
        case UPLOAD_STARTING:
            printf("Uploads are starting, type \"wifi upload\" again\n");
            return;
        case UPLOAD_SERVER_FAILED:
            printf("Uploads could not be turned on\n");
            return;
        case UPLOAD_ON:
            break;
    }
    printf("Uploads are on. PIN %s, %s\n", info.pin.c_str(),
           info.address.empty() ? "not on a network" : info.address.c_str());
}

// If the line is "wifi <word> <rest>", copies the rest
static bool Is_Command(const std::string& line, const std::string& word, std::string* rest) {
    const std::string start = "wifi " + word + " ";
    if (line.compare(0, start.size(), start) != 0 || line.size() == start.size()) {
        return false;
    }
    *rest = line.substr(start.size());
    return true;
}

static void Commands_Run() {
    while (true) {
        const std::string line = Read_Line(false);
        std::string name;
        if (line == "wifi scan") {
            Scan();
        } else if (Is_Command(line, "join", &name)) {
            if (!Wifi_JoinSaved(name)) {
                Join(name);
            }
        } else if (Is_Command(line, "password", &name)) {
            Join(name);
        } else if (Is_Command(line, "forget", &name)) {
            Wifi_Forget(name);
        } else if (line == "wifi retry") {
            if (!Wifi_Retry()) {
                printf("There is no network to join again\n");
            }
        } else if (line == "wifi cancel") {
            Wifi_Cancel();
        } else if (line == "wifi upload on") {
            Upload_TurnOn();
            vTaskDelay(pdMS_TO_TICKS(1000));  // For the PIN and address to be there
            Print_Upload();
        } else if (line == "wifi upload off") {
            Upload_TurnOff();
            Print_Upload();
        } else if (line == "wifi upload") {
            Print_Upload();
        } else if (!line.empty()) {
            printf("wifi scan             List the networks\n"
                   "wifi join <name>      Join a network. Asks for the password if it is not saved\n"
                   "wifi password <name>  Join a saved network with a new password\n"
                   "wifi retry            Join the last one again\n"
                   "wifi cancel           Stop joining\n"
                   "wifi forget <name>    Forget a saved network\n"
                   "wifi upload [on|off]  The web page that adds music. Shows its address and PIN\n");
        }
    }
}

bool WifiCommands_Start() {
    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    if (!usb_serial_jtag_is_driver_installed() && usb_serial_jtag_driver_install(&config) != ESP_OK) {
        return false;
    }
    return Service_StartTask("Wi-Fi commands", Commands_Run);
}
#endif
