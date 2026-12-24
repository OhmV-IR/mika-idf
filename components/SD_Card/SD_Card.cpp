#include "SD_Card.h"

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

SD_Result SD_Init() {
  if (SD_IsAvailable()) {
    return SD_READY;
  }
  SD_End();  // Release a card that was removed

  SD_D3_EN();

  esp_err_t err = ESP_FAIL;
  for (int attempt = 1; attempt <= SD_MOUNT_ATTEMPTS; attempt++) {
    err = SD_Mount();
    if (err == ESP_OK) {
      break;
    }
    printf("SD mount attempt %d failed: %s\r\n", attempt, esp_err_to_name(err));
    vTaskDelay(pdMS_TO_TICKS(100));
  }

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

bool SD_IsAvailable() {
  return s_card != NULL && sdmmc_get_status(s_card) == ESP_OK;
}

SD_Result SD_GetUsage(uint64_t *used, uint64_t *total) {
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

uint16_t Folder_retrieval(const char* directory, const char* fileExtension, char File_Name[][100], uint16_t maxFiles) {
  // Check if SD is available before proceeding
  if (!SD_IsAvailable()) {
    printf("SD card not available for folder retrieval\r\n");
    return 0;
  }
  
  File Path = SD_FS.open(directory);
  if (!Path) {
    printf("Path: <%s> does not exist\r\n", directory);
    return 0;
  }
  
  uint16_t fileCount = 0;
  char filePath[100];
  File file = Path.openNextFile();
  
  while (file && fileCount < maxFiles) {
    if (!file.isDirectory() && strstr(file.name(), fileExtension)) {
      strncpy(File_Name[fileCount], file.name(), 99);
      File_Name[fileCount][99] = '\0'; // Ensure null termination
      
      if (strcmp(directory, "/") == 0) {
        snprintf(filePath, 100, "%s%s", directory, file.name());
      } else {
        snprintf(filePath, 100, "%s/%s", directory, file.name());
      }
      
      printf("File found: %s\r\n", filePath);
      fileCount++;
    }
    file = Path.openNextFile();
  }
  
  Path.close();
  
  if (fileCount > 0) {
    printf("Retrieved %d %s files\r\n", fileCount, fileExtension);
    return fileCount;
  } else {
    printf("No files with extension '%s' found in directory: %s\r\n", fileExtension, directory);
    return 0;
  }
}

void Flash_test() {
  printf("/********** RAM Test**********/\r\n");
  // Get Flash size
  uint32_t flashSize = ESP.getFlashChipSize();
  Flash_Size = flashSize/1024/1024;
  printf("Flash size: %d MB \r\n", Flash_Size);
  printf("/******* RAM Test Over********/\r\n\r\n");
}