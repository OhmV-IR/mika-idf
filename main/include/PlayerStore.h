/**
 * Where the player was, so that it can go on after a restart. For PlayerService.cpp only. Shuffle and repeat are settings.
 *
 * It is not a setting, because the position keeps changing by itself, which would hold up the writing of all settings.
 * A new position adds one small entry to NVS, so saving it often does not erase flash, which would hold up the sound.
 *
 * tests/ have their own version.
 */
#pragma once
#include <cstdint>
#include <string>

struct PlayerSaved {
    std::string list;       // The folder of the playlist, such as "/Jazz", or "" for all songs
    std::string song;       // The song's path, or "" if nothing was played yet
    uint32_t position = 0;  // Seconds
};

// Call these from a task whose stack is in internal memory, as Service_StartTask's is, and not from the UI task.
PlayerSaved PlayerStore_Load();
bool PlayerStore_SaveSong(const std::string& list, const std::string& song);
bool PlayerStore_SavePosition(uint32_t seconds);
