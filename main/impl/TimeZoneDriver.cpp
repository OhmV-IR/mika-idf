#include "TimeZoneDriver.h"

#include <cstdlib>
#include <ctime>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"

// The C library's own, which no header declares. localtime_r and mktime hold this lock while they read TZ
extern "C" void __tz_lock();         // NOLINT(bugprone-reserved-identifier): the library's name
extern "C" void __tz_unlock();       // NOLINT(bugprone-reserved-identifier): the library's name
extern "C" void _tzset_unlocked();  // NOLINT(bugprone-reserved-identifier): the library's name

#if CONFIG_MIKA_TIME_ZONE_LOOKUP
// Asks only for what is needed: whether it worked, and the name of the zone
static constexpr char URL[] = "https://ipwho.is/?fields=success,timezone.id";
static constexpr int TIMEOUT_MS = 10000;

bool TimeZoneDriver_Lookup(std::string* answer) {
    esp_http_client_config_t config = {};
    config.url = URL;
    config.timeout_ms = TIMEOUT_MS;
    config.crt_bundle_attach = esp_crt_bundle_attach;  // Checks that it is the real service
    const esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        return false;
    }
    char buffer[256];  // The answer is under 100 bytes
    int length = 0;
    if (esp_http_client_open(client, 0) == ESP_OK && esp_http_client_fetch_headers(client) >= 0 &&
        esp_http_client_get_status_code(client) == 200) {
        length = esp_http_client_read_response(client, buffer, sizeof(buffer));
    }
    esp_http_client_cleanup(client);
    if (length <= 0) {
        return false;
    }
    answer->assign(buffer, length);
    return true;
}
#endif

void TimeZoneDriver_SetRule(const char* rule) {
    // setenv does not take the lock itself, and can write over the old rule while another task is reading it
    __tz_lock();
    if (rule[0] == '\0') {
        unsetenv("TZ");  // NOLINT(concurrency-mt-unsafe): TZ is only read under the lock held here
    } else {
        setenv("TZ", rule, 1);  // NOLINT(concurrency-mt-unsafe): as above
    }
    _tzset_unlocked();  // tzset would take the lock again, and wait forever
    __tz_unlock();
}
