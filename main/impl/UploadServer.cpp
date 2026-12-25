#include "UploadServer.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string_view>

#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"

#include "UploadApi.h"
#include "UploadLimit.h"

// The page, from main/upload/upload.html
extern const char PAGE[] asm("_binary_upload_html_start");  // The build adds a zero byte at its end

static constexpr int TIMEOUTS = 6;  // Of 5 seconds each without a byte, until an upload is given up

static httpd_handle_t s_server = NULL;
static UploadLimit s_limit;
static wifi_ps_type_t s_power_save = WIFI_PS_MIN_MODEM;

namespace {

// The body of a request. The connection closes if it was not read to its end, so the server never reads the rest
class Body : public UploadSource {
    public:
        explicit Body(httpd_req_t* request) : request(request), left(request->content_len) {}

        int Read(uint8_t* data, size_t length) override {
            for (int timeouts = 0; left > 0 && timeouts < TIMEOUTS;) {
                if (s_limit.Stopping()) {
                    return -1;
                }
                const int count = httpd_req_recv(request, reinterpret_cast<char*>(data), length < left ? length : left);
                if (count > 0) {
                    left -= count;
                    return count;
                }
                if (count != HTTPD_SOCK_ERR_TIMEOUT) {
                    break;
                }
                timeouts++;
            }
            return s_limit.Stopping() ? -1 : 0;
        }
        void Trusted() override { s_limit.Trusted(); }
        bool Read_To_End() const { return left == 0; }

    private:
        httpd_req_t* const request;
        size_t left;
};

}  // namespace

// ---- The socket ----

// What the server makes of a failed recv or send
static int Socket_Result(int result) {
    if (result >= 0) {
        return result;
    }
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
}

// All that the server receives and sends goes through these two, also what it does before and after a handler
static int Receive(httpd_handle_t, int socket, char* data, size_t length, int flags) {
    if (!s_limit.MayReceive(socket, std::chrono::steady_clock::now())) {
        return HTTPD_SOCK_ERR_FAIL;
    }
    return Socket_Result(recv(socket, data, length, flags));
}

static int Send(httpd_handle_t, int socket, const char* data, size_t length, int flags) {
    if (!s_limit.MaySend(socket, std::chrono::steady_clock::now())) {
        return HTTPD_SOCK_ERR_FAIL;
    }
    return Socket_Result(send(socket, data, length, flags));
}

static esp_err_t Opened(httpd_handle_t server, int socket) {
    s_limit.Opened(socket);
    const bool limited = httpd_sess_set_recv_override(server, socket, Receive) == ESP_OK &&
                         httpd_sess_set_send_override(server, socket, Send) == ESP_OK;
    return limited ? ESP_OK : ESP_FAIL;
}

// ---- The requests ----

static const char* Status_Line(int status) {
    switch (status) {
        case 200:
            return "200 OK";
        case 400:
            return "400 Bad Request";
        case 401:
            return "401 Unauthorized";
        case 404:
            return "404 Not Found";
        case 409:
            return "409 Conflict";
        case 413:
            return "413 Content Too Large";
        case 415:
            return "415 Unsupported Media Type";
        case 429:
            return "429 Too Many Requests";
        case 503:
            return "503 Service Unavailable";
        case 507:
            return "507 Insufficient Storage";
        default:
            return "500 Internal Server Error";
    }
}

static esp_err_t Send_Page(httpd_req_t* request) {
    httpd_resp_set_type(request, "text/html; charset=utf-8");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    httpd_resp_set_hdr(request, "X-Content-Type-Options", "nosniff");
    // Nothing from anywhere else, and no other page may show this one in a frame
    httpd_resp_set_hdr(request, "Content-Security-Policy",
                       "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; connect-src 'self'; "
                       "form-action 'none'; base-uri 'none'; frame-ancestors 'none'");
    const esp_err_t sent = httpd_resp_send(request, PAGE, HTTPD_RESP_USE_STRLEN);
    s_limit.Done();
    // A body that came with it is never read. ESP_FAIL closes the connection
    return request->content_len > 0 ? ESP_FAIL : sent;
}

static esp_err_t Handle_Request(httpd_req_t* request) {
    if (s_limit.Stopping()) {
        return ESP_FAIL;
    }
    char pin[16] = {};
    const bool has_pin = httpd_req_get_hdr_value_str(request, "X-Pin", pin, sizeof(pin)) == ESP_OK;
    Body body(request);
    const UploadReply reply = UploadApi_Handle({request->uri, has_pin ? pin : NULL, request->content_len, &body});
    httpd_resp_set_status(request, Status_Line(reply.status));
    httpd_resp_set_type(request, "application/json");
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    const bool close = reply.close || !body.Read_To_End();
    if (close) {
        httpd_resp_set_hdr(request, "Connection", "close");
    }
    const esp_err_t sent = httpd_resp_send(request, reply.body.data(), reply.body.size());
    s_limit.Done();
    // ESP_FAIL closes the connection. Otherwise the server would first read the rest of the request, however long
    return close ? ESP_FAIL : sent;
}

bool UploadServer_Start() {
    // Without the network stack, opening the server would crash. Does nothing if Wi-Fi started it
    if (esp_netif_init() != ESP_OK) {
        return false;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    // In PSRAM, which this task may use because it never writes to the internal flash
    config.task_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    config.task_priority = 2;  // Below audio and Wi-Fi
    config.core_id = 0;        // With the other services
    config.max_open_sockets = 4;
    config.max_uri_handlers = 2;
    config.max_req_hdr_len = 2048;  // A browser can send cookies of another device that had this address
    config.lru_purge_enable = true;
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.open_fn = Opened;
    s_limit.Start();
    const esp_err_t result = httpd_start(&s_server, &config);
    if (result != ESP_OK) {
        printf("Upload: %s\n", esp_err_to_name(result));
        s_server = NULL;
        return false;
    }
    httpd_uri_t page = {};
    page.uri = "/";
    page.method = HTTP_GET;
    page.handler = Send_Page;
    httpd_uri_t api = {};
    api.uri = "/api/*";
    api.method = HTTP_POST;
    api.handler = Handle_Request;
    if (httpd_register_uri_handler(s_server, &page) != ESP_OK || httpd_register_uri_handler(s_server, &api) != ESP_OK) {
        httpd_stop(s_server);
        s_server = NULL;
        return false;
    }
    // Power save delays what arrives, which makes uploads many times slower
    if (esp_wifi_get_ps(&s_power_save) == ESP_OK) {
        esp_wifi_set_ps(WIFI_PS_NONE);
    }
    return true;
}

void UploadServer_Stop() {
    if (s_server == NULL) {
        return;
    }
    s_limit.Stop(std::chrono::steady_clock::now());  // Or httpd_stop would wait for as long as a client likes
    httpd_stop(s_server);
    s_server = NULL;
    esp_wifi_set_ps(s_power_save);
}

std::string UploadServer_Address() {
    // As a station on somebody's network, or as the access point
    for (const char* key : {"WIFI_STA_DEF", "WIFI_AP_DEF"}) {
        esp_netif_t* netif = esp_netif_get_handle_from_ifkey(key);
        esp_netif_ip_info_t address = {};
        if (netif != NULL && esp_netif_is_netif_up(netif) && esp_netif_get_ip_info(netif, &address) == ESP_OK &&
            address.ip.addr != 0) {
            char text[24];
            snprintf(text, sizeof(text), "http://" IPSTR, IP2STR(&address.ip));
            return text;
        }
    }
    return "";
}

uint32_t UploadServer_Random() {
    return esp_random();  // Truly random while the radio is on
}
