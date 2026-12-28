#include "CalendarDriver.h"

#include <strings.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

#include "CalendarLogic.h"
#include "HttpsTurn.h"
#include "PsramAllocator.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "http_parser.h"

using std::chrono::steady_clock;

static constexpr int TIMEOUT_MS = 20000;  // Of each step. A server can take long to put a large calendar together
static constexpr std::chrono::minutes LONGEST_ANSWER{4};
static constexpr size_t MOST = 32 * 1024 * 1024;
static constexpr size_t LEAST_INTERNAL = 8 * 1024;  // As in WeatherDriver.cpp
static constexpr int REQUEST_BUFFER = 1536;         // The link and the few headers must fit
static constexpr int MOST_REDIRECTS = 3;
static constexpr size_t REST_AFTER = 16 * 1024;

// ESP-IDF writes an address into the log if it cannot read it, or if it is redirected to one without encryption. So both
// are found out here first
static bool Is_Good(const char* url) {
    http_parser_url parts;
    http_parser_url_init(&parts);
    return strncasecmp(url, "https://", 8) == 0 && http_parser_parse_url(url, strlen(url), 0, &parts) == 0;
}

static esp_err_t On_Event(esp_http_client_event_t* event) {
    if (event->event_id == HTTP_EVENT_ON_HEADER && strcasecmp(event->header_key, "Location") == 0) {
        auto* const location = static_cast<PsramString*>(event->user_data);
        try {
            *location = event->header_value;
        } catch (const std::bad_alloc&) {
            location->clear();  // As if there was none
        }
    }
    return ESP_OK;
}

static CalendarAnswer Read_Body(esp_http_client_handle_t client, const std::function<bool(std::string_view)>& take) {
    char part[1024];
    size_t total = 0;
    size_t rested = 0;
    int length = 0;
    const auto start = steady_clock::now();
    while ((length = esp_http_client_read(client, part, sizeof(part))) > 0) {
        if (!take({part, static_cast<size_t>(length)})) {
            return CALENDAR_ANSWER_REFUSED;
        }
        total += length;
        if (total > MOST || steady_clock::now() - start > LONGEST_ANSWER) {
            printf("Calendar: too large\n");
            return CALENDAR_ANSWER_NONE;
        }
        if (total - rested >= REST_AFTER) {
            rested = total;
            vTaskDelay(1);  // The idle task needs a moment now and then, or the watchdog complains
        }
    }
    return length == 0 ? CALENDAR_ANSWER_ALL : CALENDAR_ANSWER_NONE;  // The calendar itself has a mark at its end
}

CalendarAnswer CalendarDriver_Read(const std::string& link, const std::function<bool(std::string_view)>& take) {
    if (!Is_Good(link.c_str())) {
        return CALENDAR_ANSWER_REFUSED;
    }
    const std::lock_guard<std::mutex> turn(g_https_turn);
    if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) < LEAST_INTERNAL) {
        printf("Calendar: too little internal memory to read it now\n");
        return CALENDAR_ANSWER_NONE;
    }
    PsramString location;
    esp_http_client_config_t config = {};
    config.url = link.c_str();
    config.timeout_ms = TIMEOUT_MS;
    config.crt_bundle_attach = esp_crt_bundle_attach;  // Checks that it is the real server
    config.buffer_size_tx = REQUEST_BUFFER;
    config.event_handler = On_Event;
    config.user_data = &location;
    const std::unique_ptr<struct esp_http_client, decltype(&esp_http_client_cleanup)> client(esp_http_client_init(&config),
                                                                                         esp_http_client_cleanup);
    if (client == nullptr) {
        return CALENDAR_ANSWER_NONE;
    }
    std::string host = Calendar_HostOf(link);
    for (int redirects = 0; redirects <= MOST_REDIRECTS; redirects++) {
        location.clear();
        if (esp_http_client_open(client.get(), 0) != ESP_OK || esp_http_client_fetch_headers(client.get()) < 0) {
            return CALENDAR_ANSWER_NONE;
        }
        const int status = esp_http_client_get_status_code(client.get());
        if (status == 200) {
            return Read_Body(client.get(), take);
        }
        if (status < 300 || status >= 400) {
            printf("Calendar: the server answered %d\n", status);
            // 408 and 429 ask to come back later
            return status >= 400 && status < 500 && status != 408 && status != 429 ? CALENDAR_ANSWER_REFUSED
                                                                                   : CALENDAR_ANSWER_NONE;
        }
        if (location.starts_with('/') && !location.starts_with("//")) {
            location.insert(0, "https://" + host);  // Another place on the same server
        }
        if (!Is_Good(location.c_str())) {
            printf("Calendar: led to an address that cannot be used\n");
            return CALENDAR_ANSWER_REFUSED;
        }
        host = Calendar_HostOf(std::string(location));
        esp_http_client_close(client.get());
        if (esp_http_client_set_url(client.get(), location.c_str()) != ESP_OK) {
            return CALENDAR_ANSWER_NONE;
        }
    }
    return CALENDAR_ANSWER_REFUSED;
}
