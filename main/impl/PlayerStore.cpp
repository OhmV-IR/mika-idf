#include "PlayerStore.h"

#include <cstdio>

#include "nvs.h"

#include "Services.h"

// A namespace of its own. The factory reset erases all of NVS, so this too. NVS is set up by the settings
static const char* const NAMESPACE = "player";
static const char* const SONG_KEY = "song";          // The list, a line break and the song, so that they match
static const char* const POSITION_KEY = "position";

// Opened each time, because a failed write can make the settings close all of NVS and open it again
template <typename Work>
static esp_err_t With_Store(nvs_open_mode_t mode, Work work) {
    esp_err_t result = ESP_FAIL;
    Service_UseFlash([&] {
        nvs_handle_t handle = 0;
        result = nvs_open(NAMESPACE, mode, &handle);
        if (result == ESP_OK) {
            result = work(handle);
            if (result == ESP_OK && mode == NVS_READWRITE) {
                result = nvs_commit(handle);
            }
            nvs_close(handle);
        }
    });
    if (result != ESP_OK && result != ESP_ERR_NVS_NOT_FOUND) {
        printf("Player: could not %s where it was (%s)\n", mode == NVS_READWRITE ? "save" : "read", esp_err_to_name(result));
    }
    return result;
}

PlayerSaved PlayerStore_Load() {
    PlayerSaved saved;
    With_Store(NVS_READONLY, [&saved](nvs_handle_t handle) {
        size_t size = 0;  // Including the zero at the end
        esp_err_t result = nvs_get_str(handle, SONG_KEY, NULL, &size);
        if (result != ESP_OK) {
            return result;
        }
        std::string text(size, '\0');
        result = nvs_get_str(handle, SONG_KEY, text.data(), &size);
        if (result != ESP_OK) {
            return result;
        }
        text.resize(size - 1);
        const size_t end = text.find('\n');
        if (end != std::string::npos) {
            saved.list = text.substr(0, end);
            saved.song = text.substr(end + 1);
        }
        nvs_get_u32(handle, POSITION_KEY, &saved.position);  // Stays 0 if it was never saved
        return ESP_OK;
    });
    return saved;
}

bool PlayerStore_SaveSong(const std::string& list, const std::string& song) {
    const std::string text = list + "\n" + song;
    return With_Store(NVS_READWRITE, [&text](nvs_handle_t handle) {
               return nvs_set_str(handle, SONG_KEY, text.c_str());
           }) == ESP_OK;
}

bool PlayerStore_SavePosition(uint32_t seconds) {
    return With_Store(NVS_READWRITE, [seconds](nvs_handle_t handle) {
               return nvs_set_u32(handle, POSITION_KEY, seconds);
           }) == ESP_OK;
}
