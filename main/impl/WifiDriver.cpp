#include "WifiDriver.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>

#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_netif.h"
#include "esp_wifi.h"

#include "Events.h"
#include "Services.h"

static bool Check(esp_err_t result, const char* action) {
    if (result != ESP_OK) {
        printf("Wi-Fi: could not %s (%s)\n", action, esp_err_to_name(result));
    }
    return result == ESP_OK;
}

static void Report(decltype(WifiWork::type) type, uint8_t detail = 0, uint32_t check = 0) {
    Event event = {EVENT_WIFI_WORK, {}};
    event.wifi_work = {type, detail, check};
    Events_Publish(event);
}

// Runs on ESP-IDF's event task, whose stack is small, so it only passes on what happened
static void On_Wifi_Event(void*, esp_event_base_t, int32_t id, void* data) {
    switch (id) {
        case WIFI_EVENT_SCAN_DONE:
            Report(WifiWork::SCANNED, static_cast<wifi_event_sta_scan_done_t*>(data)->status == 0 ? 1 : 0);
            break;
        case WIFI_EVENT_STA_CONNECTED:  // Comes after the password was accepted
            Report(WifiWork::LINKED);
            break;
        case WIFI_EVENT_STA_DISCONNECTED:
            Report(WifiWork::UNLINKED, static_cast<wifi_event_sta_disconnected_t*>(data)->reason);
            break;
        default:
            break;
    }
}

static void On_Ip_Event(void*, esp_event_base_t, int32_t id, void*) {
    if (id == IP_EVENT_STA_GOT_IP) {
        Report(WifiWork::ADDRESSED);
    } else if (id == IP_EVENT_STA_LOST_IP) {
        esp_wifi_disconnect();  // Which is reported as well, and then the service joins again
    }
}

bool WifiDriver_Start() {
    if (!Check(esp_netif_init(), "start the network")) {
        return false;
    }
    const esp_err_t loop = esp_event_loop_create_default();
    if (loop != ESP_ERR_INVALID_STATE && !Check(loop, "start the events")) {  // That one means that it exists
        return false;
    }
    // The second one is for the hotspot. ESP-IDF restarts the device if there is no memory for it, so not later
    if (esp_netif_create_default_wifi_sta() == NULL || esp_netif_create_default_wifi_ap() == NULL) {
        return false;
    }
    const wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    return Check(esp_wifi_init(&config), "start the radio") &&
           // Otherwise ESP-IDF keeps a copy of the password, which would stay after forgetting the network
           Check(esp_wifi_set_storage(WIFI_STORAGE_RAM), "set the storage") &&
           Check(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, On_Wifi_Event, NULL, NULL),
                 "listen to the radio") &&
           Check(esp_event_handler_instance_register(IP_EVENT, ESP_EVENT_ANY_ID, On_Ip_Event, NULL, NULL),
                 "listen to the network") &&
           Check(esp_wifi_set_mode(WIFI_MODE_STA), "set the mode") && Check(esp_wifi_start(), "turn the radio on");
}

bool WifiDriver_Scan() {
    return Check(esp_wifi_scan_start(NULL, false), "scan");
}

void WifiDriver_StopScan() {
    Check(esp_wifi_scan_stop(), "stop the scan");
}

static WifiSecurity Security(wifi_auth_mode_t mode) {
    switch (mode) {
        case WIFI_AUTH_OPEN:
        case WIFI_AUTH_OWE:  // Encrypted, but without a password
            return WIFI_OPEN;
        case WIFI_AUTH_WPA_PSK:
        case WIFI_AUTH_WPA2_PSK:
        case WIFI_AUTH_WPA_WPA2_PSK:
        case WIFI_AUTH_WPA3_PSK:
        case WIFI_AUTH_WPA2_WPA3_PSK:
        case WIFI_AUTH_WPA3_EXT_PSK:
        case WIFI_AUTH_WPA3_EXT_PSK_MIXED_MODE:
            return WIFI_PASSWORD;
        default:
            return WIFI_UNSUPPORTED;
    }
}

std::vector<WifiFound> WifiDriver_TakeFound() {
    std::vector<WifiFound> found;
    // One at a time, because a record is large and there can be dozens
    static wifi_ap_record_t record;
    while (esp_wifi_scan_get_ap_record(&record) == ESP_OK) {
        const char* name = reinterpret_cast<const char*>(record.ssid);
        found.push_back({std::string(name, strnlen(name, sizeof(record.ssid))), record.rssi, Security(record.authmode)});
    }
    esp_wifi_clear_ap_list();  // Fails if the last record was already taken, and then there is nothing left to free
    return found;
}

bool WifiDriver_Connect(const WifiNetwork& network) {
    wifi_config_t config = {};
    // Both fields may be filled completely, without a zero at the end
    memcpy(config.sta.ssid, network.name.data(), std::min(network.name.size(), sizeof(config.sta.ssid)));
    memcpy(config.sta.password, network.password.data(), std::min(network.password.size(), sizeof(config.sta.password)));
    // Of several routers with this name, use the strongest
    config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    config.sta.threshold.rssi = -127;
    // A network that is known to have a password is not joined if it is open, because it would be somebody else's
    config.sta.threshold.authmode = network.password.empty() ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA_PSK;
    config.sta.pmf_cfg.capable = true;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    config.sta.owe_enabled = network.password.empty();
    const bool set = Check(esp_wifi_set_config(WIFI_IF_STA, &config), "use this network");
    return set && Check(esp_wifi_connect(), "join the network");
}

void WifiDriver_Disconnect() {
    Check(esp_wifi_disconnect(), "leave the network");
}

// ---- The device's own network ----

bool WifiDriver_StartHotspot(const WifiNetwork& network, uint8_t most_devices) {
    wifi_config_t config = {};
    config.ap.ssid_len = static_cast<uint8_t>(std::min(network.name.size(), sizeof(config.ap.ssid)));
    memcpy(config.ap.ssid, network.name.data(), config.ap.ssid_len);
    memcpy(config.ap.password, network.password.data(), std::min(network.password.size(), sizeof(config.ap.password)));
    config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    config.ap.pmf_cfg.capable = true;
    config.ap.max_connection = most_devices;  // Each takes memory
    // The part that joins networks stays on, so that going back changes nothing for it. ESP-IDF only takes the
    // configuration once the mode is set
    return Check(esp_wifi_set_mode(WIFI_MODE_APSTA), "turn the hotspot on") &&
           Check(esp_wifi_set_config(WIFI_IF_AP, &config), "set up the hotspot");
}

bool WifiDriver_StopHotspot() {
    return Check(esp_wifi_set_mode(WIFI_MODE_STA), "turn the hotspot off");
}

// ---- Is there internet? ----

// Pages that exist for this. They answer 204 and have no content. A network with a login page answers something else.
// Two, because one of them can be blocked or down
static const char* const CHECK_URLS[] = {
    "http://cp.cloudflare.com/generate_204",
    "http://connectivitycheck.gstatic.com/generate_204",
};
static constexpr int CHECK_TIMEOUT_MS = 5000;

static bool Has_Internet() {
    for (const char* url : CHECK_URLS) {
        esp_http_client_config_t config = {};
        config.url = url;
        config.timeout_ms = CHECK_TIMEOUT_MS;
        config.disable_auto_redirect = true;
        const esp_http_client_handle_t client = esp_http_client_init(&config);
        if (client == NULL) {
            continue;
        }
        const bool online = esp_http_client_perform(client) == ESP_OK && esp_http_client_get_status_code(client) == 204;
        esp_http_client_cleanup(client);
        if (online) {
            return true;
        }
    }
    return false;
}

// Held while using the two below
static std::mutex s_check_mutex;
static uint32_t s_wanted_check = 0;
static bool s_checking = false;

static void Check_Run() {
    uint32_t check = 0;
    bool online = false;
    while (true) {
        {
            std::lock_guard<std::mutex> lock(s_check_mutex);
            if (check == s_wanted_check) {  // Otherwise the result is of an earlier connection
                s_checking = false;
                break;
            }
            check = s_wanted_check;
        }
        online = Has_Internet();
    }
    Report(WifiWork::CHECKED, online ? 1 : 0, check);
    Service_LogMemory("after checking for internet");
}

void WifiDriver_CheckInternet(uint32_t check) {
    std::lock_guard<std::mutex> lock(s_check_mutex);
    s_wanted_check = check;
    if (s_checking) {
        return;
    }
    // In a task of its own, because looking up a name can take long and cannot be interrupted
    s_checking = Service_StartTask("Wi-Fi check", Check_Run, 6144);
    if (!s_checking) {
        printf("Wi-Fi: too little memory to check the internet\n");
        Report(WifiWork::CHECKED, 0, check);
    }
}
