#include "WeatherDriver.h"

#include <cstdio>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"

static constexpr int TIMEOUT_MS = 10000;
static constexpr size_t MOST = 64 * 1024;  // The answer about a large city has all its postal codes
// The connection itself takes about 5 KB of internal memory for less than a second, and all else is in PSRAM. With less than
// this it would still work, but leave next to nothing for Wi-Fi and sound, so the weather waits.
static constexpr size_t LEAST_INTERNAL = 6 * 1024;

bool WeatherDriver_Get(const char* url, PsramString* answer) {
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < LEAST_INTERNAL) {
        printf("Weather: too little internal memory to ask now\n");
        return false;
    }
    esp_http_client_config_t config = {};
    config.url = url;
    config.timeout_ms = TIMEOUT_MS;
    config.crt_bundle_attach = esp_crt_bundle_attach;  // Checks that it is the real service
    const esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        return false;
    }
    answer->clear();
    bool complete = false;
    if (esp_http_client_open(client, 0) == ESP_OK && esp_http_client_fetch_headers(client) >= 0 &&
        esp_http_client_get_status_code(client) == 200) {
        char part[512];
        int length = 0;
        try {
            while (answer->size() < MOST && (length = esp_http_client_read(client, part, sizeof(part))) > 0) {
                answer->append(part, length);
            }
            complete = length >= 0;
        } catch (const std::bad_alloc&) {  // Not out of here, or the connection would stay open
        }
    }
    esp_http_client_cleanup(client);
    return complete && !answer->empty();
}
