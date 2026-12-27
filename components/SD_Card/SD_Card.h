#pragma once
#include "Arduino.h"
#include <cstring>
#include "FS.h"
#include <esp_err.h>

#include "TCA9554PWR.h"

#define SD_CLK_PIN      14
#define SD_CMD_PIN      17 
#define SD_D0_PIN       16 

typedef enum {
  SD_READY,         // Mounted, files are available
  SD_NO_CARD,       // Nothing answered. A completely dead card looks the same, as the slot has no card detect
  SD_UNREADABLE,    // A card is there but cannot be used, for example because it is exFAT. Ask for a FAT32 card
  SD_DRIVER_ERROR,  // A fault on our side, such as too little memory. Says nothing about the card
} SD_Result;

// The card's files, with paths from its root ("/A.mp3"). Use this instead of Arduino's SD_MMC,
// which is never mounted. The same files are under "/sdcard" for fopen().
extern fs::FS SD_FS;

extern uint16_t Flash_Size;

// Mount the card. Never formats it. Does nothing if a working card is already mounted.
// Call it again after a card was removed or replaced: close all files on the old card first.
// Blocks for up to a few seconds, so do not call it from the UI once the app is running.
SD_Result SD_Init();

// SD_Init, for trying again and again while there is no card: tries once, and logs nothing if that fails.
SD_Result SD_Retry();

// Ask the card whether it is still there. False after it was removed, even if it was put back,
// until SD_Init mounts it again.
bool SD_IsAvailable();

// How full the card is, in bytes. If the result is not SD_READY, it says why, and nothing is set. A card that was put
// in after SD_Init last looked counts as no card.
// Can take seconds on a slow card. Not while another task calls SD_Init or SD_End.
SD_Result SD_GetUsage(uint64_t *used, uint64_t *total);

// Unmount the card. Close all files on it first.
void SD_End();

// Flash memory test function
void Flash_test();

// Search for a specific file in a directory
bool File_Search(const char* directory, const char* fileName);

// The mounted card's drive number in FatFS, for f_opendir and the like. -1 if no card is mounted.
int SD_FatDrive();
