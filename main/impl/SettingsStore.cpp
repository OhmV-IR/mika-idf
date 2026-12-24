#include "SettingsStore.h"

#include <cstdio>

#include "esp_partition.h"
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

// After a write that failed, NVS can refuse everything until it is opened again. Only for when all settings are to be
// erased: if opening it does not help, this erases the whole partition
static void Reopen() {
    for (int attempt = 0; attempt < 3; attempt++) {
        s_handle = 0;
        nvs_flash_deinit();  // Also closes the handles of others
        if (attempt > 0) {
            nvs_flash_erase();
        }
        // Only writing shows if it works
        if (SettingsStore_Open() && nvs_set_i32(s_handle, "probe", 1) == ESP_OK &&
            nvs_erase_key(s_handle, "probe") == ESP_OK && nvs_commit(s_handle) == ESP_OK) {
            return;
        }
    }
    s_handle = 0;  // So that the next SettingsStore_Erase tries this again
}

bool SettingsStore_Erase() {
    for (int attempt = 0; attempt < 2; attempt++) {
        esp_err_t result = nvs_erase_all(s_handle);
        if (Check(result == ESP_OK ? nvs_commit(s_handle) : result, "erase", "the stored values")) {
            return true;
        }
        Reopen();
    }
    return false;
}

// Overwrites the partition with zeros and then erases it
static esp_err_t Wipe(const esp_partition_t* partition) {
    static const uint8_t ZEROS[256] = {};
    // Erasing sets bits to 1. If power is cut during that, a value that is marked as erased, with zeros, could count again.
    // Writing sets bits to 0, so that cannot happen here, and after it nothing is left that could come back
    for (size_t offset = 0; offset < partition->size; offset += sizeof(ZEROS)) {
        const esp_err_t result = esp_partition_write(partition, offset, ZEROS, sizeof(ZEROS));
        if (result != ESP_OK) {
            return result;
        }
    }
    return esp_partition_erase_range(partition, 0, partition->size);
}

bool SettingsStore_EraseFlash() {
    const esp_partition_t* partition =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, NVS_DEFAULT_PART_NAME);
    if (partition == NULL) {
        return false;
    }
    s_handle = 0;
    nvs_flash_deinit();  // Also closes the handles of others, so nothing can write to the partition from now on
    const esp_err_t result = Wipe(partition);
    if (result == ESP_OK) {
        printf("Settings: erased the flash\n");
        return true;
    }
    printf("Settings: could not erase the flash (%s)\n", esp_err_to_name(result));
    Reopen();
    return false;
}
