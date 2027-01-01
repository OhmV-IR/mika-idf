/**
 * The music player: plays songs of the library in a queue, with shuffle, repeat and seek, and goes on after a restart.
 *
 *   Player_Play(playlist.id, Library_Songs(playlist.id)[3]);  // The playlist, from that song
 *   ...
 *   case EVENT_PLAYER: {  // event.player has the state, song, position and length, shuffle, repeat and card
 *       Song song;
 *       if (Library_Song(event.player.song, &song)) { ... }  // For the title, artist and cover
 *
 * A screen that opens gets the current values with Player_Status, or Events_Latest(EVENT_PLAYER).
 *
 * The player uses the sound like any other, see AudioService.h: when the radio or another sound starts, it pauses and
 * keeps its place, and playing again stops the other. A double press of the button plays and pauses, or stops and starts
 * the radio while that is what plays.
 *
 * When the card is removed it stops, with a message, and when a card is put in it mounts it and scans it again, once
 * nothing has a file open any more (CardUse.h). A song
 * that cannot be played is skipped with a message, and after 5 in a row it stops. After a restart it is paused at the
 * song and position where it was.
 *
 * The functions only leave a note for the player's task, so they are quick and safe from any task, but not from an
 * interrupt or the constructor of a global variable. What they changed arrives as EVENT_PLAYER.
 */
#pragma once
#include <cstdint>

#include "Events.h"

#if CONFIG_MIKA_MUSIC
bool Player_Start();

// Plays the songs of this playlist of Library_Playlists, from this song. With LIBRARY_NO_SONG from the first, or with
// shuffle from any. Does nothing if the playlist is empty.
void Player_Play(uint32_t playlist, uint32_t song);

// Puts this song after the current one. Several such songs play in the opposite order of the calls
void Player_PlayNext(uint32_t song);

// Goes on where it was. If there is nothing to go on with, it plays all songs
void Player_Resume();
void Player_Pause();
void Player_Toggle();  // Plays or pauses

// What a double press of the button does: also stops the radio, or goes on with it if that is what was stopped
void Player_ToggleAll();

// For the sleep timer. The first pauses the music, or stops the radio if that is what plays. A double press then goes on
// with the same. The second pauses at the end of the song that plays, whichever that is by then, and at the start of the
// one after it. It does so once, after which Player_StopsAfterSong is false again
void Player_PauseAll();
void Player_StopAfterSong(bool stop);
bool Player_StopsAfterSong();

void Player_Next();
void Player_Previous();  // After 3 seconds of a song, to its start. Before that, to the song before it
void Player_Seek(uint32_t seconds);

// For a shutdown, before the SD card is closed: the player keeps its place, and until the restart it takes no more
// commands and mounts no card. Returns at once. Call it before AudioFile_LeaveCard.
void Player_LeaveCard();
bool Player_HasLeftCard();  // True once no card is being mounted. Also if Player_Start was not called

// These are SETTING_SHUFFLE and SETTING_REPEAT, which can be set too
void Player_SetShuffle(bool shuffle);
void Player_SetRepeat(RepeatMode repeat);

PlayerEvent Player_Status();

#else  // Without the music, what others ask the player for is only about the radio, if there is one

#include "RadioService.h"

inline PlayerEvent Player_Status() {
    return {};
}

inline void Player_Resume() {}
inline void Player_Pause() {}
inline void Player_StopAfterSong(bool) {}
inline bool Player_StopsAfterSong() {
    return false;
}

inline void Player_PauseAll() {
    Radio_Stop();
}

// Stops the radio, or plays the last station again. RadioService.cpp calls it for a double press of the button
inline void Player_ToggleAll() {
    const RadioStatus radio = Radio_Status();
    if (radio.state == RADIO_CONNECTING || radio.state == RADIO_PLAYING) {
        Radio_Stop();
    } else {
        Radio_Play(radio.station);
    }
}
#endif
