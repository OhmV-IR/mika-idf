#include "PlayerService.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <deque>
#include <mutex>
#include <random>
#include <string>
#include <utility>

#include "AudioFile.h"
#include "AudioService.h"
#include "CardUse.h"
#include "LibraryService.h"
#include "Messages.h"
#include "PlayQueue.h"
#include "PlayerStore.h"
#include "RadioService.h"
#include "SD_Card.h"
#include "Services.h"
#include "Settings.h"

using Clock = std::chrono::steady_clock;

static constexpr uint32_t TICK_MS = 100;                     // Also the longest silence between two songs, about
static constexpr uint32_t RESTART_AFTER_MS = 3000;           // Previous then goes to the start of the song
static constexpr uint32_t MOST_FAILURES = 5;                 // In a row, then it stops
static constexpr std::chrono::seconds STUCK_AFTER(20);       // Without any sound, a song cannot be played
static constexpr std::chrono::seconds SAVE_EVERY(10);        // Of the position, while playing
static constexpr std::chrono::seconds CARD_CHECK_EVERY(1);   // Whether it is still there
static constexpr std::chrono::seconds CARD_RETRY_EVERY(3);   // Whether there is one again
static constexpr size_t MOST_COMMANDS = 16;

namespace {

struct Command {
    enum Type : uint8_t { PLAY, PLAY_NEXT, RESUME, PAUSE, PAUSE_ALL, TOGGLE, TOGGLE_ALL, NEXT, PREVIOUS, SEEK } type = TOGGLE;
    uint32_t first = 0;   // The playlist, song or seconds
    uint32_t second = 0;  // The song of PLAY
};

}  // namespace

static EventInbox s_inbox("Player", {EVENT_PLAYER_WORK, EVENT_BUTTON, EVENT_LIBRARY});

// Held while using the ones below. Never held during any work
static std::mutex s_mutex;
static std::deque<Command> s_commands;
static PlayerEvent s_status = {};
static bool s_leaving = false;   // Player_LeaveCard was called
static bool s_mounting = false;  // The task may be mounting a card
static bool s_stop_after_song = false;

// ---- Everything from here on is only used by the player's task, and by Player_Start before that ----

static PlayQueue* s_queue;
static std::string s_list;  // The folder of the queue's playlist, "" for all songs
static uint32_t s_playlist = LIBRARY_ALL_SONGS;  // Its number
static PlayerState s_state = PLAYER_STOPPED;
static uint32_t s_position_ms = 0;  // In the current song
static uint32_t s_seconds = 0;      // Its length, 0 if unknown

// While s_open, the file source was asked to play the current song, and may hold it paused
static bool s_open = false;
static uint32_t s_attempt = 0;
static uint32_t s_start_ms = 0;  // Where that attempt began
static uint32_t s_failures = 0;  // Songs in a row that could not be played
static Clock::time_point s_progress_at;

static bool s_card = false;
static SD_Result s_card_result = SD_NO_CARD;  // Of the last try to mount one
static Clock::time_point s_card_at;

// What was saved before the restart, until it is in the queue
static PlayerSaved s_restore;
static bool s_restoring = false;    // Not found yet
static bool s_play_found = false;   // Play was asked for while looking
static bool s_fill_queue = false;   // Found while the library was being scanned, so the list may get longer

static bool s_radio_paused = false;  // By the button or the sleep timer. The button then starts it again

static PlayerSaved s_saved;  // What the store has
static Clock::time_point s_saved_at;

static RepeatMode Repeat() {
    return static_cast<RepeatMode>(SETTING_REPEAT.Get());
}

static bool Leaving() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_leaving;
}

static bool Scanning() {
    Event event;
    return Events_Latest(EVENT_LIBRARY, &event) && event.library.scanning;
}

// ---- Saving and publishing ----

static void Save() {
    s_saved_at = Clock::now();
    if (s_restoring) {
        return;  // Nothing new to remember, and what was saved is still wanted
    }
    Song song;
    if (!Library_Song(s_queue->Current(), &song)) {
        return;
    }
    // The position first: after a power cut between the two, the song before starts at the position of the new one, which
    // is mostly its beginning
    const uint32_t position = s_position_ms / 1000;
    if (position != s_saved.position && PlayerStore_SavePosition(position)) {
        s_saved.position = position;
    }
    if ((song.path != s_saved.song || s_list != s_saved.list) && PlayerStore_SaveSong(s_list, song.path)) {
        s_saved.song = song.path;
        s_saved.list = s_list;
    }
}

static CardState Card() {
    if (s_card) {
        return STORAGE_CARD_READY;
    }
    return s_card_result == SD_UNREADABLE     ? STORAGE_CARD_UNREADABLE
           : s_card_result == SD_DRIVER_ERROR ? STORAGE_CARD_UNKNOWN
                                              : STORAGE_CARD_NONE;
}

static void Publish() {
    const PlayerEvent status = {s_state,
                                Repeat(),
                                SETTING_SHUFFLE.Get(),
                                s_queue->Current(),
                                s_position_ms / 1000,
                                s_queue->Empty() ? 0 : s_seconds,
                                Card(),
                                s_playlist};
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (status == s_status) {
            return;
        }
        s_status = status;
    }
    Event event = {EVENT_PLAYER, {}};
    event.player = status;
    Events_Publish(event);
}

// ---- Playing ----

static void Close_File() {
    if (s_open) {
        Audio_StopIf(AudioFile_Source());
        s_open = false;
    }
}

// Takes what is new in the current song: its length, and no position
static void New_Song() {
    Close_File();
    Song song;
    s_seconds = Library_Song(s_queue->Current(), &song) ? song.seconds : 0;
    s_position_ms = 0;
}

static void Stop_At_Start() {
    Close_File();
    s_state = PLAYER_STOPPED;
    s_position_ms = 0;
}

static void Song_Failed();

// Plays the current song from this position. False if there is no card to play it from
static bool Start_Song(uint32_t position_ms) {
    if (Leaving()) {
        return false;
    }
    if (!s_card || !SD_IsAvailable()) {
        Message_Show("No SD card", "Put in a card to play music.");
        return false;
    }
    Song song;
    if (!Library_Song(s_queue->Current(), &song)) {
        Song_Failed();
        return true;
    }
    s_seconds = song.seconds;
    if (s_seconds > 0 && position_ms / 1000 >= s_seconds) {
        position_ms = 0;  // It would end at once
    }
    s_position_ms = position_ms;
    s_start_ms = position_ms;
    s_attempt = AudioFile_Choose(song.path.c_str(), position_ms, s_seconds);
    Audio_Play(AudioFile_Source());
    s_open = true;
    s_state = PLAYER_PLAYING;
    s_progress_at = Clock::now();
    Save();
    return true;
}

// The current song changed: goes on playing, or waits at its start
static void Go_To_Current() {
    const bool playing = s_state == PLAYER_PLAYING;
    New_Song();
    if (!playing || !Start_Song(0)) {
        s_state = PLAYER_PAUSED;
        Save();
    }
}

// At the end of the queue, which is back at its start
static void End_Of_List() {
    New_Song();
    s_state = PLAYER_STOPPED;
    Save();
}

static void Song_Failed() {
    Close_File();
    Song song;
    const bool known = Library_Song(s_queue->Current(), &song);
    s_failures++;
    if (s_failures >= MOST_FAILURES) {
        printf("Player: stopping after %u songs that cannot be played\n", static_cast<unsigned>(s_failures));
        s_failures = 0;
        Stop_At_Start();
        Message_Show("Music stopped", "5 songs in a row cannot be played.");
        Save();
        return;
    }
    printf("Player: cannot play %s\n", known ? song.path.c_str() : "a song that is gone");
    const std::string text = "Cannot play " + (known ? song.title : std::string("a song that is gone")) + ".";
    Message_Show("Song skipped", text.c_str());
    s_state = PLAYER_PLAYING;
    // Never the same one again, also with repeat one
    if (s_queue->Next(Repeat())) {
        New_Song();
        if (!Start_Song(0)) {
            s_state = PLAYER_STOPPED;
        }
    } else {
        End_Of_List();
    }
}

static void Card_Removed() {
    const bool playing = s_state != PLAYER_STOPPED;
    Close_File();
    s_card = false;
    s_card_result = SD_NO_CARD;
    s_card_at = Clock::now();
    s_state = PLAYER_STOPPED;
    printf("Player: the SD card was removed\n");
    if (playing) {
        Message_Show("SD card removed", "Music stopped. Put the card back to play it.");
    }
    Save();
}

// Whether to stop here, which is asked for once
static bool Take_Stop_After_Song() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return std::exchange(s_stop_after_song, false);
}

static void Song_Ended(bool sound) {
    if (!SD_IsAvailable()) {
        Card_Removed();
        return;
    }
    if (!sound) {
        if (s_start_ms > 0) {  // Perhaps only the position was wrong
            Start_Song(0);
        } else {
            Song_Failed();
        }
        return;
    }
    const bool stop = Take_Stop_After_Song();
    if (Repeat() == REPEAT_ONE || s_queue->Next(Repeat())) {
        New_Song();
        if (stop) {
            s_state = PLAYER_PAUSED;
            Save();
        } else if (!Start_Song(0)) {
            s_state = PLAYER_STOPPED;
        }
    } else {
        End_Of_List();
    }
}

// Follows the file source while it has the current song
static void Watch_Song() {
    if (!s_open) {
        return;
    }
    const FileStatus status = AudioFile_FileStatus();
    // For a shutdown the file is closed, which is not a song that ends or fails. Asked after the status, so that nothing
    // in it can come from that
    if (Leaving()) {
        return;
    }
    const bool started = status.attempt == s_attempt;
    if (started && status.position_ms != s_position_ms) {
        s_position_ms = status.position_ms;
        s_progress_at = Clock::now();
    }
    // Something else has the sound: the radio, another sound, or a shutdown
    if (!Audio_IsCurrent(AudioFile_Source()) || status.chosen != s_attempt) {
        s_open = false;  // Do not stop what is not ours
        s_state = PLAYER_PAUSED;
        Save();
        return;
    }
    if (started) {
        if (status.sound) {
            s_failures = 0;
        }
        if (s_seconds == 0) {
            s_seconds = status.seconds;
        }
    }
    if (s_state != PLAYER_PLAYING) {
        s_progress_at = Clock::now();
    } else if (started && status.ended) {
        s_open = false;  // Nothing to stop
        Song_Ended(status.sound);
    } else if (Clock::now() - s_progress_at >= STUCK_AFTER) {
        if (SD_IsAvailable()) {
            Song_Failed();
        } else {
            Card_Removed();
        }
    }
}

// ---- What the user wants ----

// The playlist with this folder, or all songs
static uint32_t Playlist_Of(const std::string& folder) {
    if (!folder.empty()) {
        for (const Playlist& playlist : Library_Playlists()) {
            if (playlist.id != LIBRARY_ALL_SONGS && playlist.path == folder) {
                return playlist.id;
            }
        }
    }
    return LIBRARY_ALL_SONGS;
}

static std::string Folder_Of(uint32_t playlist) {
    if (playlist != LIBRARY_ALL_SONGS) {
        for (const Playlist& candidate : Library_Playlists()) {
            if (candidate.id == playlist) {
                return candidate.path;
            }
        }
    }
    return "";
}

// False if the playlist has no songs
static bool Fill_Queue(uint32_t playlist, uint32_t song) {
    const LibrarySongs songs = Library_Songs(playlist);
    if (songs.empty()) {
        return false;
    }
    const auto found = std::find(songs.begin(), songs.end(), song);
    s_queue->Set(songs, found == songs.end() ? PlayQueue::ANY : static_cast<size_t>(found - songs.begin()),
                 SETTING_SHUFFLE.Get());
    s_list = Folder_Of(playlist);
    s_playlist = playlist;
    return true;
}

// The user chose something else than what was saved
static void Forget_Restore() {
    s_restoring = false;
    s_play_found = false;
    s_fill_queue = false;
}

static void Play(uint32_t playlist, uint32_t song) {
    if (!Fill_Queue(playlist, song)) {
        return;
    }
    Forget_Restore();
    s_failures = 0;
    New_Song();
    if (!Start_Song(0)) {
        s_state = PLAYER_STOPPED;
    }
}

static void Resume() {
    s_failures = 0;
    if (s_state == PLAYER_PLAYING) {
        return;
    }
    if (s_restoring && Scanning()) {
        s_play_found = true;  // Once the saved song is found
        return;
    }
    Song song;
    // Nothing chosen yet, or the queue is from another card, which was taken out since
    if (s_queue->Empty() || (!s_open && s_card && !Scanning() && !Library_Song(s_queue->Current(), &song))) {
        if (!s_card) {
            Message_Show("No SD card", "Put in a card to play music.");
        }
        Play(LIBRARY_ALL_SONGS, LIBRARY_NO_SONG);
        return;
    }
    if (s_open) {  // Held where it was
        AudioFile_Pause(s_attempt, false);
        s_state = PLAYER_PLAYING;
        s_progress_at = Clock::now();
        return;
    }
    Start_Song(s_position_ms);
}

static void Pause() {
    s_play_found = false;
    if (s_state != PLAYER_PLAYING) {
        return;
    }
    if (s_open) {
        AudioFile_Pause(s_attempt, true);
    }
    s_state = PLAYER_PAUSED;
    Save();
}

// True if there was a radio to stop
static bool Stop_Radio() {
    const RadioState radio = Radio_Status().state;
    if (radio != RADIO_CONNECTING && radio != RADIO_PLAYING) {
        return false;
    }
    Radio_Stop();
    s_radio_paused = true;
    return true;
}

static void Next() {
    if (s_queue->Empty()) {
        return;
    }
    s_failures = 0;
    if (s_queue->Next(Repeat())) {
        Go_To_Current();
    } else {
        End_Of_List();
    }
}

static void Seek(uint32_t seconds) {
    if (s_queue->Empty()) {
        return;
    }
    if (s_seconds > 0) {
        seconds = std::min(seconds, s_seconds - 1);
    }
    s_failures = 0;
    if (s_state == PLAYER_PLAYING) {
        Start_Song(seconds * 1000);
    } else {
        Close_File();
        s_position_ms = seconds * 1000;
        s_state = PLAYER_PAUSED;
        Save();
    }
}

static void Previous() {
    if (s_queue->Empty()) {
        return;
    }
    s_failures = 0;
    if (s_position_ms <= RESTART_AFTER_MS && s_queue->Previous(Repeat())) {
        Go_To_Current();
    } else {
        Seek(0);
    }
}

static void Play_Next(uint32_t song) {
    Song found;
    if (!Library_Song(song, &found)) {
        return;
    }
    Forget_Restore();
    const bool first = s_queue->Empty();
    s_queue->PlayNext(song);
    if (first) {
        s_seconds = found.seconds;
        s_position_ms = 0;
        s_state = PLAYER_PAUSED;
    }
}

static void Toggle_All();

static void Carry_Out(const Command& command) {
    switch (command.type) {
        case Command::PLAY:
            Play(command.first, command.second);
            break;
        case Command::PLAY_NEXT:
            Play_Next(command.first);
            break;
        case Command::RESUME:
            Resume();
            break;
        case Command::PAUSE:
            Pause();
            break;
        case Command::PAUSE_ALL:
            if (!Stop_Radio()) {
                Radio_Stop();  // Or it would come back by itself after the test of an address
            }
            Pause();
            break;
        case Command::TOGGLE:
            if (s_state == PLAYER_PLAYING || s_play_found) {  // Also takes back a play that is still to come
                Pause();
            } else {
                Resume();
            }
            break;
        case Command::TOGGLE_ALL:
            Toggle_All();
            break;
        case Command::NEXT:
            Next();
            break;
        case Command::PREVIOUS:
            Previous();
            break;
        case Command::SEEK:
            Seek(command.first);
            break;
    }
}

// The button plays and pauses the music, unless the radio is what plays
static void Toggle_All() {
    if (Stop_Radio()) {
        return;
    }
    const RadioStatus radio = Radio_Status();
    if (s_radio_paused && s_state != PLAYER_PLAYING && !radio.name.empty()) {  // No name: every station was removed
        s_radio_paused = false;
        Radio_Play(radio.station);
    } else {
        Carry_Out({Command::TOGGLE});
    }
}

// ---- The card, and what was saved ----

static void Watch_Card() {
    const Clock::time_point now = Clock::now();
    if (s_card) {
        if (now - s_card_at >= CARD_CHECK_EVERY) {
            s_card_at = now;
            if (!SD_IsAvailable()) {
                Card_Removed();
            }
        }
        return;
    }
    // Mounting closes the old card. No event from the library yet means that it is still to be started, which must come
    // before it is told to scan again
    Event library;
    if (now - s_card_at < CARD_RETRY_EVERY || !Events_Latest(EVENT_LIBRARY, &library) || library.library.scanning) {
        return;
    }
    s_card_at = now;
    SD_Result result = SD_NO_CARD;
    bool tried = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_leaving) {
            return;
        }
        s_mounting = true;  // Player_HasLeftCard waits for this
    }
    {
        const CardMount mount;  // Nothing has a file of the old card open, and nothing opens one meanwhile
        if (mount.Allowed()) {
            result = SD_Retry();
            tried = true;
        }
    }
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_mounting = false;
    }
    if (!tried || Leaving()) {
        return;  // Someone still has a file open, such as an upload that waits for data, or a shutdown came meanwhile
    }
    if (result == SD_READY) {
        printf("Player: an SD card was put in\n");
        s_card = true;
        Library_Rescan();
    } else if (result == SD_UNREADABLE && s_card_result != SD_UNREADABLE) {
        Message_Show("Cannot read card", "Use a FAT32 card.");
    }
    s_card_result = result;
}

// For a shutdown: keeps the place, and does nothing with the card from here on
static void Let_Go() {
    if (s_open) {
        const FileStatus status = AudioFile_FileStatus();
        if (status.attempt == s_attempt) {
            s_position_ms = status.position_ms;
        }
        s_open = false;  // Audio_Stop and AudioFile_LeaveCard are the shutdown's to call
    }
    if (s_state == PLAYER_PLAYING) {
        s_state = PLAYER_PAUSED;
        Save();
        Publish();
    }
}

// Puts what was saved into the queue, once the library has it
static void Restore() {
    if (s_restoring) {
        const uint32_t song = Library_Find(s_restore.song);
        if (song == LIBRARY_NO_SONG) {
            Event event;
            // With no songs at all there may be no card yet, so keep waiting
            if (Events_Latest(EVENT_LIBRARY, &event) && !event.library.scanning && event.library.songs > 0) {
                Forget_Restore();
                s_state = PLAYER_STOPPED;
                s_position_ms = 0;
            }
            return;
        }
        uint32_t playlist = Playlist_Of(s_restore.list);
        const LibrarySongs songs = Library_Songs(playlist);
        if (std::find(songs.begin(), songs.end(), song) == songs.end()) {
            playlist = LIBRARY_ALL_SONGS;
        }
        Fill_Queue(playlist, song);
        s_restoring = false;
        s_fill_queue = Scanning();
        New_Song();
        if (s_restore.position < s_seconds || s_seconds == 0) {
            s_position_ms = s_restore.position * 1000;
        }
        s_state = PLAYER_PAUSED;
        if (s_play_found) {
            s_play_found = false;
            Resume();
        }
    } else if (s_fill_queue && !Scanning()) {  // The list may have been found only in part
        s_fill_queue = false;
        const uint32_t song = s_queue->Current();
        const LibrarySongs songs = Library_Songs(Playlist_Of(s_list));
        if (songs.size() != s_queue->Size() && std::find(songs.begin(), songs.end(), song) != songs.end()) {
            Fill_Queue(Playlist_Of(s_list), song);
        }
    }
}

static void Player_Run() {
    while (true) {
        Event event;
        const bool received = s_inbox.Receive(&event, TICK_MS);
        if (Leaving()) {
            Let_Go();
            continue;
        }
        if (received) {
            if (event.type == EVENT_BUTTON && event.button.kind == PRESS_DOUBLE && !event.button.ringing) {
                Toggle_All();
            } else if (event.type == EVENT_LIBRARY) {
                Restore();
            }
        }
        while (true) {
            Command command;
            {
                std::lock_guard<std::mutex> lock(s_mutex);
                if (s_commands.empty()) {
                    break;
                }
                command = s_commands.front();
                s_commands.pop_front();
            }
            // The sleep timer may end after the button stopped the radio
            if (command.type != Command::PAUSE_ALL && command.type != Command::TOGGLE_ALL) {
                s_radio_paused = false;  // The user has turned to the music
            }
            Carry_Out(command);
        }
        s_queue->SetShuffle(SETTING_SHUFFLE.Get());
        Watch_Card();
        Watch_Song();
        if (s_state == PLAYER_PLAYING && Clock::now() - s_saved_at >= SAVE_EVERY) {
            Save();
        }
        Publish();
    }
}

bool Player_Start() {
    s_queue = new PlayQueue(std::random_device{}());
    s_card = SD_IsAvailable();
    s_card_result = s_card ? SD_READY : SD_NO_CARD;
    s_card_at = Clock::now();
    s_restore = PlayerStore_Load();
    s_saved = s_restore;
    s_restoring = !s_restore.song.empty();
    if (s_restoring) {
        s_state = PLAYER_PAUSED;
        s_position_ms = s_restore.position * 1000;
    }
    Publish();
    // 8192 bytes, to mount a card
    return Service_StartTaskInPsram("Player", Player_Run, 8192);
}

// ---- For other tasks ----

static void Send(const Command& command) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        if (s_leaving || s_commands.size() >= MOST_COMMANDS) {
            return;  // A shutdown, or the task has stopped or did not start
        }
        s_commands.push_back(command);
    }
    Events_Publish({EVENT_PLAYER_WORK, {}});
}

void Player_Play(uint32_t playlist, uint32_t song) {
    Send({Command::PLAY, playlist, song});
}

void Player_PlayNext(uint32_t song) {
    Send({Command::PLAY_NEXT, song});
}

void Player_Resume() {
    Send({Command::RESUME});
}

void Player_Pause() {
    Send({Command::PAUSE});
}

void Player_PauseAll() {
    Send({Command::PAUSE_ALL});
}

void Player_StopAfterSong(bool stop) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_stop_after_song = stop;
}

bool Player_StopsAfterSong() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_stop_after_song;
}

void Player_Toggle() {
    Send({Command::TOGGLE});
}

void Player_ToggleAll() {
    Send({Command::TOGGLE_ALL});
}

void Player_Next() {
    Send({Command::NEXT});
}

void Player_Previous() {
    Send({Command::PREVIOUS});
}

void Player_Seek(uint32_t seconds) {
    Send({Command::SEEK, seconds});
}

void Player_SetShuffle(bool shuffle) {
    SETTING_SHUFFLE.Set(shuffle);
    Events_Publish({EVENT_PLAYER_WORK, {}});
}

void Player_SetRepeat(RepeatMode repeat) {
    SETTING_REPEAT.Set(repeat);
    Events_Publish({EVENT_PLAYER_WORK, {}});
}

void Player_LeaveCard() {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_leaving = true;
        s_commands.clear();
    }
    Events_Publish({EVENT_PLAYER_WORK, {}});
}

bool Player_HasLeftCard() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_leaving && !s_mounting;
}

PlayerEvent Player_Status() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_status;
}
