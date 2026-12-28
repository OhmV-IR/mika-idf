#include "PairedStore.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "nvs.h"
#include "nvs_flash.h"

static constexpr const char* SPACE = "mika";
static constexpr const char* KEY = "paired";

namespace {
struct Stored {
    uint8_t address[6];
    char name[LINK_LONGEST_NAME + 1];
};
}  // namespace

bool PairedStore_Start() {
    esp_err_t result = nvs_flash_init();
    if (result == ESP_ERR_NVS_NO_FREE_PAGES || result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        printf("The storage could not be read, so all pairings are lost\n");
        result = nvs_flash_erase() == ESP_OK ? nvs_flash_init() : ESP_FAIL;
    }
    return result == ESP_OK;
}

std::vector<PairedDevice> PairedStore_Load() {
    std::vector<PairedDevice> devices;
    nvs_handle_t space = 0;
    if (nvs_open(SPACE, NVS_READONLY, &space) != ESP_OK) {
        return devices;  // Nothing was saved yet
    }
    std::array<Stored, ChipLogic::MOST_PAIRED> stored = {};
    size_t bytes = sizeof(stored);
    if (nvs_get_blob(space, KEY, stored.data(), &bytes) == ESP_OK) {
        for (size_t i = 0; i < bytes / sizeof(Stored); i++) {
            stored[i].name[LINK_LONGEST_NAME] = '\0';
            PairedDevice device = {{}, stored[i].name};
            std::copy(std::begin(stored[i].address), std::end(stored[i].address), device.address.begin());
            devices.push_back(device);
        }
    }
    nvs_close(space);
    return devices;
}

void PairedStore_Save(const std::vector<PairedDevice>& devices) {
    std::array<Stored, ChipLogic::MOST_PAIRED> stored = {};
    const size_t count = std::min(devices.size(), stored.size());
    for (size_t i = 0; i < count; i++) {
        std::copy(devices[i].address.begin(), devices[i].address.end(), stored[i].address);
        strlcpy(stored[i].name, devices[i].name.c_str(), sizeof(stored[i].name));
    }
    nvs_handle_t space = 0;
    esp_err_t result = nvs_open(SPACE, NVS_READWRITE, &space);
    if (result == ESP_OK) {
        result = nvs_set_blob(space, KEY, stored.data(), count * sizeof(Stored));
        if (result == ESP_OK) {
            result = nvs_commit(space);
        }
        nvs_close(space);
    }
    if (result != ESP_OK) {
        printf("The paired headphones could not be saved (%s)\n", esp_err_to_name(result));
    }
}
