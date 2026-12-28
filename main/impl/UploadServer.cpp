#include "UploadServer.h"

#include "esp_random.h"

#include "UploadApi.h"
#include "WebServer.h"

// The page, from main/upload/upload.html
extern const char PAGE[] asm("_binary_upload_html_start");  // The build adds a zero byte at its end

bool UploadServer_Start() {
    return WebServer_Start({PAGE, "X-Pin", UploadApi_Handle, false});
}

void UploadServer_Stop() {
    WebServer_Stop();
}

std::string UploadServer_Address(bool hotspot) {
    return WebServer_Address(hotspot);
}

uint32_t UploadServer_Random() {
    return esp_random();  // Truly random while the radio is on
}
