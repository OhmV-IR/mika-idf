#include "SettingsStore.h"

#include <cstdio>

#include "nvs.h"
#include "nvs_flash.h"

static nvs_handle_t s_handle = 0;  // While it is 0, every function below fails

bool SettingsStore_Open() {
    // Arduino has done this before setup(), and then it does nothing. Never erase NVS here if it fails: Wi-Fi uses it
    // too, and a full NVS is not an error. Arduino itself erases NVS if its format is from a newer ESP-IDF, or if it
    // has no free page left, such as after making the partition smaller. NVS always keeps one free, even when full.
    esp_err_t result = nvs_flash_init();
    if (result == ESP_OK) {
        result = nvs_open("settings", NVS_READWRITE, &s_handle);
    }
    if (result != ESP_OK) {
        printf("Settings: cannot use NVS (%s)\n", esp_err_to_name(result));
    }
    return result == ESP_OK;
}

// Logs only the key, because the value may be a password
static bool Check(esp_err_t result, const char* action, const char* key) {
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND) {
        printf("Settings: could not %s %s (%s)\n", action, key, esp_err_to_name(result));
    }
    return result == ESP_OK;
}

bool SettingsStore_Read(const char* key, int32_t* value) {
    return Check(nvs_get_i32(s_handle, key, value), "read", key);
}

bool SettingsStore_Read(const char* key, std::string* value) {
    size_t size = 0;  // Including the zero at the end
    esp_err_t result = nvs_get_str(s_handle, key, NULL, &size);
    if (result == ESP_OK) {
        value->resize(size);
        result = nvs_get_str(s_handle, key, value->data(), &size);
    }
    if (!Check(result, "read", key)) {
        return false;
    }
    value->resize(size - 1);
    return true;
}

bool SettingsStore_Write(const char* key, int32_t value) {
    esp_err_t result = nvs_set_i32(s_handle, key, value);
    return Check(result == ESP_OK ? nvs_commit(s_handle) : result, "save", key);
}

bool SettingsStore_Write(const char* key, const std::string& value) {
    esp_err_t result = nvs_set_str(s_handle, key, value.c_str());
    return Check(result == ESP_OK ? nvs_commit(s_handle) : result, "save", key);
}

bool SettingsStore_Erase() {
    esp_err_t result = nvs_erase_all(s_handle);
    return Check(result == ESP_OK ? nvs_commit(s_handle) : result, "erase", "the stored values");
}
