#include "SetupServer.h"

#include <atomic>
#include <cstdio>

#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include "DnsAnswer.h"
#include "Services.h"
#include "SetupApi.h"
#include "WebServer.h"

// The page, from main/setup/setup.html
extern const char PAGE[] asm("_binary_setup_html_start");  // The build adds a zero byte at its end

// ---- The name server ----

static constexpr int DNS_PORT = 53;

static std::atomic<bool> s_dns_wanted = false;
static std::atomic<bool> s_dns_runs = false;

static bool Own_Address(esp_ip4_addr_t* address) {
    esp_netif_t* const netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    esp_netif_ip_info_t info = {};
    if (netif == NULL || !esp_netif_is_netif_up(netif) || esp_netif_get_ip_info(netif, &info) != ESP_OK) {
        return false;
    }
    *address = info.ip;
    return true;
}

static void Answer_Names(int socket) {
    uint8_t packet[DNS_MOST_BYTES];
    while (s_dns_wanted) {
        sockaddr_storage from = {};
        socklen_t from_length = sizeof(from);
        const int length = recvfrom(socket, packet, sizeof(packet), 0, reinterpret_cast<sockaddr*>(&from), &from_length);
        esp_ip4_addr_t address;
        if (length <= 0 || !Own_Address(&address)) {  // Nothing came for a while
            continue;
        }
        const size_t answer = Dns_Answer(packet, static_cast<size_t>(length), reinterpret_cast<const uint8_t*>(&address.addr));
        if (answer > 0) {
            sendto(socket, packet, answer, 0, reinterpret_cast<const sockaddr*>(&from), from_length);
        }
    }
}

static void Dns_Run() {
    const int server = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in here = {};
    here.sin_family = AF_INET;
    here.sin_port = htons(DNS_PORT);
    here.sin_addr.s_addr = htonl(INADDR_ANY);
    const timeval wait = {0, 500 * 1000};  // How long stopping can take
    if (server >= 0 && setsockopt(server, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof(wait)) == 0 &&
        bind(server, reinterpret_cast<const sockaddr*>(&here), sizeof(here)) == 0) {
        Answer_Names(server);
    } else {
        printf("Setup: no name server, so the page does not open by itself\n");
    }
    if (server >= 0) {
        close(server);
    }
    s_dns_runs = false;
}

static void Stop_Dns() {
    s_dns_wanted = false;
    while (s_dns_runs) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

// ---- For the service ----

bool SetupServer_Start() {
    if (!WebServer_Start({PAGE, "X-Setup", SetupApi_Handle, true})) {
        return false;
    }
    s_dns_wanted = true;
    s_dns_runs = true;
    if (!Service_StartTaskInPsram("Setup names", Dns_Run)) {
        s_dns_runs = false;  // The screen shows the address as well
    }
    return true;
}

void SetupServer_Stop() {
    Stop_Dns();
    WebServer_Stop();
}

std::string SetupServer_Address() {
    return WebServer_Address(true);
}

int SetupServer_Phones() {
    wifi_sta_list_t phones = {};
    return esp_wifi_ap_get_sta_list(&phones) == ESP_OK ? phones.num : 0;
}

uint32_t SetupServer_Random() {
    return esp_random();  // Truly random while the radio is on
}
