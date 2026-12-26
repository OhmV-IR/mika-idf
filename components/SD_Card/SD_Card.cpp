#include "SD_Card.h"

#include <mutex>

#include "esp_log.h"
#include "ff.h"  // Before diskio_sdmmc.h, which needs its types
#include "diskio_sdmmc.h"
#include "driver/sdmmc_host.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "vfs_api.h"

#define SD_MOUNT_POINT    "/sdcard"
#define SD_MOUNT_ATTEMPTS 3

uint16_t Flash_Size = 0;

static FSImplPtr s_fs_impl(new VFSImpl());
fs::FS SD_FS(s_fs_impl);

static sdmmc_card_t *s_card = NULL;  // NULL while no card is mounted
static SD_Result s_last_result = SD_NO_CARD;  // Of SD_Init
// Held while s_card is used or changes, because unmounting frees the card while other tasks may ask about it
static std::recursive_mutex s_card_mutex;

static void SD_D3_EN(){
  Set_EXIO(EXIO_PIN3, High);
  vTaskDelay(pdMS_TO_TICKS(10));
}

// Mounted here instead of with SD_MMC.begin(), which hides why a mount failed.
static esp_err_t SD_Mount() {
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  host.slot = SDMMC_HOST_SLOT_1;
  // DEINIT_ARG must stay: without it the host is not released when unmounting
  host.flags = SDMMC_HOST_FLAG_1BIT | SDMMC_HOST_FLAG_DEINIT_ARG;
  host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;

  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  slot.width = 1;
  slot.clk = (gpio_num_t)SD_CLK_PIN;
  slot.cmd = (gpio_num_t)SD_CMD_PIN;
  slot.d0 = (gpio_num_t)SD_D0_PIN;
  slot.d1 = GPIO_NUM_NC;
  slot.d2 = GPIO_NUM_NC;
  slot.d3 = GPIO_NUM_NC;

  esp_vfs_fat_sdmmc_mount_config_t config = {};
  config.format_if_mount_failed = false;  // Never change this: it would erase the user's files
  config.max_files = 5;

  return esp_vfs_fat_sdmmc_mount(SD_MOUNT_POINT, &host, &slot, &config, &s_card);
}

static SD_Result SD_ResultFromError(esp_err_t err) {
  switch (err) {
    case ESP_OK:
      return SD_READY;
    case ESP_ERR_TIMEOUT:        // Nothing answered
      return SD_NO_CARD;
    case ESP_ERR_NO_MEM:
    case ESP_ERR_INVALID_ARG:
    case ESP_ERR_INVALID_STATE:
      return SD_DRIVER_ERROR;
    default:                     // It answered, but has no FAT filesystem or is faulty
      return SD_UNREADABLE;
  }
}

// With quiet set, the drivers' own errors are not logged either
static esp_err_t SD_MountAttempts(int attempts, bool quiet) {
  static const char *const TAGS[] = {"sdmmc_common", "sdmmc_sd", "sdmmc_req", "sdmmc_cmd", "vfs_fat_sdmmc"};
  esp_log_level_t levels[sizeof(TAGS) / sizeof(TAGS[0])];
  if (quiet) {
    for (size_t i = 0; i < sizeof(TAGS) / sizeof(TAGS[0]); i++) {
      levels[i] = esp_log_level_get(TAGS[i]);
      esp_log_level_set(TAGS[i], ESP_LOG_NONE);
    }
  }
  esp_err_t err = ESP_FAIL;
  for (int attempt = 1; attempt <= attempts; attempt++) {
    err = SD_Mount();
    if (err == ESP_OK) {
      break;
    }
    if (!quiet) {
      printf("SD mount attempt %d failed: %s\r\n", attempt, esp_err_to_name(err));
      vTaskDelay(pdMS_TO_TICKS(100));
    }
  }
  if (quiet) {
    for (size_t i = 0; i < sizeof(TAGS) / sizeof(TAGS[0]); i++) {
      esp_log_level_set(TAGS[i], levels[i]);
    }
  }
  return err;
}

static SD_Result SD_Mounted(int attempts, bool quiet) {
  std::lock_guard<std::recursive_mutex> lock(s_card_mutex);
  if (SD_IsAvailable()) {
    return SD_READY;
  }
  SD_End();  // Release a card that was removed

  SD_D3_EN();

  const esp_err_t err = SD_MountAttempts(attempts, quiet);

  SD_Result result = SD_ResultFromError(err);
  s_last_result = result;
  if (result != SD_READY) {
    s_card = NULL;
    return result;
  }
  s_fs_impl->mountpoint(SD_MOUNT_POINT);

  uint64_t totalBytes = 0;
  uint64_t freeBytes = 0;
  if (esp_vfs_fat_info(SD_MOUNT_POINT, &totalBytes, &freeBytes) == ESP_OK) {
    printf("SD card: %llu MB total, %llu MB free\r\n", totalBytes/(1024*1024), freeBytes/(1024*1024));
  }
  return SD_READY;
}

SD_Result SD_Init() {
  return SD_Mounted(SD_MOUNT_ATTEMPTS, false);
}

SD_Result SD_Retry() {
  return SD_Mounted(1, true);
}

bool SD_IsAvailable() {
  std::lock_guard<std::recursive_mutex> lock(s_card_mutex);
  return s_card != NULL && sdmmc_get_status(s_card) == ESP_OK;
}

SD_Result SD_GetUsage(uint64_t *used, uint64_t *total) {
  std::lock_guard<std::recursive_mutex> lock(s_card_mutex);
  if (s_card == NULL) {
    return s_last_result == SD_READY ? SD_NO_CARD : s_last_result;
  }
  if (!SD_IsAvailable()) {
    return SD_NO_CARD;
  }
  uint64_t size = 0;
  uint64_t available = 0;
  if (esp_vfs_fat_info(SD_MOUNT_POINT, &size, &available) != ESP_OK) {
    return SD_IsAvailable() ? SD_UNREADABLE : SD_NO_CARD;  // It may have been taken out just now
  }
  *used = size - available;
  *total = size;
  return SD_READY;
}

void SD_End() {
  std::lock_guard<std::recursive_mutex> lock(s_card_mutex);
  if (s_card == NULL) {
    return;
  }
  s_fs_impl->mountpoint(NULL);
  esp_err_t err = esp_vfs_fat_sdcard_unmount(SD_MOUNT_POINT, s_card);
  if (err != ESP_OK) {
    printf("SD unmount failed: %s\r\n", esp_err_to_name(err));
  }
  s_card = NULL;
}

bool File_Search(const char* directory, const char* fileName) {
  // Check if SD is available before proceeding
  if (!SD_IsAvailable()) {
    printf("SD card not available for file search\r\n");
    return false;
  }
  
  File Path = SD_FS.open(directory);
  if (!Path) {
    printf("Path: <%s> does not exist\r\n", directory);
    return false;
  }
  
  File file = Path.openNextFile();
  while (file) {
    if (strcmp(file.name(), fileName) == 0) {
      if (strcmp(directory, "/") == 0)
        printf("File '%s%s' found in root directory.\r\n", directory, fileName);
      else
        printf("File '%s/%s' found in root directory.\r\n", directory, fileName);
      Path.close();
      return true;
    }
    file = Path.openNextFile();
  }
  
  if (strcmp(directory, "/") == 0)
    printf("File '%s%s' not found in root directory.\r\n", directory, fileName);
  else
    printf("File '%s/%s' not found in root directory.\r\n", directory, fileName);
  
  Path.close();
  return false;
}

int SD_FatDrive() {
  std::lock_guard<std::recursive_mutex> lock(s_card_mutex);
  if (s_card == NULL) {
    return -1;
  }
  BYTE drive = ff_diskio_get_pdrv_card(s_card);
  return drive == 0xFF ? -1 : drive;
}

void Flash_test() {
  printf("/********** RAM Test**********/\r\n");
  // Get Flash size
  uint32_t flashSize = ESP.getFlashChipSize();
  Flash_Size = flashSize/1024/1024;
  printf("Flash size: %d MB \r\n", Flash_Size);
  printf("/******* RAM Test Over********/\r\n\r\n");
}