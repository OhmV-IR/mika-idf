// Tests for the music player: the queue, and the service with a pretend library, sound and card. See CMakeLists.txt for
// how to run them. With "restart", it starts as after a restart, with something saved.
#include "AudioFile.h"
#include "AudioService.h"
#include "CardUse.h"
#include "Events.h"
#include "LibraryService.h"
#include "Messages.h"
#include "PlayQueue.h"
#include "PlayerCommands.h"
#include "PlayerService.h"
#include "PlayerStore.h"
#include "RadioService.h"
#include "SD_Card.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

// ---- What the service needs ----

static std::mutex s_mutex;  // Held while using the fakes below

// A name in another script, far longer than 99 bytes, in folders 10 deep
static const std::string LONG_PATH = [] {
    std::string path;
    for (int i = 0; i < 10; i++) {
        path += "/folder number " + std::to_string(i);
    }
    path += "/";
    for (int i = 0; i < 100; i++) {
        path += "\xC3\xA9";
    }
    return path + ".mp3";
}();

// The songs are numbered from 1. Playlist 1 is "/Jazz" with songs 1 to 5, playlist 2 "/Pop" with 6 to 8
struct FakeSong {
    std::string path;
    uint32_t seconds;
};
static std::vector<FakeSong> s_songs = {
    {"/Jazz/1.mp3", 200}, {"/Jazz/2.mp3", 200}, {LONG_PATH, 200},  {"/Jazz/4.mp3", 200},
    {"/Jazz/5.mp3", 200}, {"/Pop/6.mp3", 100},  {"/Pop/7.mp3", 100}, {"/Pop/8.mp3", 0},
};
static bool s_card = true;
static uint32_t s_listed = 0;  // How many of the songs the library has found, as the last EVENT_LIBRARY said
static SD_Result s_retry = SD_NO_CARD;
static int s_rescans = 0;
static std::set<std::string> s_broken;  // Paths that cannot be played

std::vector<Playlist> Library_Playlists() {
    return {{LIBRARY_ALL_SONGS, "All songs", "/", 8}, {1, "Jazz", "/Jazz", 5}, {2, "Pop", "/Pop", 3}};
}

LibrarySongs Library_Songs(uint32_t playlist) {
    std::lock_guard<std::mutex> lock(s_mutex);
    LibrarySongs songs;
    for (uint32_t id = 1; id <= s_listed; id++) {
        if (playlist == LIBRARY_ALL_SONGS || (playlist == 1) == (id <= 5)) {
            songs.push_back(id);
        }
    }
    return songs;
}

bool Library_Song(uint32_t id, Song* song) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (id < 1 || id > s_listed) {
        return false;
    }
    *song = {id, s_songs[id - 1].path, "Title " + std::to_string(id), "", "", 0, s_songs[id - 1].seconds};
    return true;
}

uint32_t Library_Find(const std::string& path) {
    std::lock_guard<std::mutex> lock(s_mutex);
    for (uint32_t id = 1; id <= s_listed; id++) {
        if (s_songs[id - 1].path == path) {
            return id;
        }
    }
    return LIBRARY_NO_SONG;
}

void Library_Rescan() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_rescans++;
}

static void Publish_Library(bool scanning, uint32_t songs) {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_listed = songs;
    }
    Event event = {EVENT_LIBRARY, {}};
    event.library = {scanning, songs};
    Events_Publish(event);
}

class FakeSource final : public AudioSource {
    public:
        bool Start() override { return true; }
        void Stop() override {}
        uint32_t SampleRate() override { return 0; }
        size_t Read(int32_t*, size_t) override { return 0; }
        bool Finished() override { return false; }
};

static FakeSource s_file_source;
static FakeSource s_other_source;
static const AudioSource* s_wanted = nullptr;
static std::string s_path;       // Chosen last
static uint32_t s_start_ms = 0;  // The same
static int s_plays = 0;          // Times the file source was asked to play
static int s_stops = 0;          // Times it was stopped
static FileStatus s_file = {};
static bool s_paused = false;

static int s_chosen_times = 0;

uint32_t AudioFile_Choose(const char* path, uint32_t start_ms, uint32_t) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_chosen_times++;
    s_path = path;
    s_start_ms = start_ms;
    return ++s_file.chosen;
}

void AudioFile_Pause(uint32_t attempt, bool paused) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (attempt == s_file.chosen) {
        s_paused = paused;
    }
}

FileStatus AudioFile_FileStatus() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_file;
}

AudioSource& AudioFile_Source() { return s_file_source; }

// The pretend file starts at once. A broken one ends without sound
void Audio_Play(AudioSource& source) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_wanted = &source;
    if (&source == &s_file_source) {
        s_plays++;
        s_paused = false;
        s_file.attempt = s_file.chosen;
        s_file.position_ms = s_start_ms;
        s_file.sound = false;
        s_file.ended = s_broken.count(s_path) != 0;
        s_file.seconds = 0;
    }
}

bool Audio_IsCurrent(const AudioSource& source) {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_wanted == &source;
}

void Audio_StopIf(const AudioSource& source) {
    std::lock_guard<std::mutex> lock(s_mutex);
    if (s_wanted == &source) {
        s_wanted = nullptr;
        s_stops++;
    }
}

static RadioStatus s_radio = {};
static int s_radio_plays = 0;

RadioStatus Radio_Status() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_radio;
}
void Radio_Play(size_t station) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_radio.state = RADIO_PLAYING;
    s_radio.name = "FIP";
    s_radio.station = station;
    s_wanted = &s_other_source;
    s_radio_plays++;
}
void Radio_Stop() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_radio.state = RADIO_STOPPED;
}
static void Remove_Stations() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_radio = {};
}

bool SD_IsAvailable() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_card;
}

static std::atomic<int> s_retries = 0;
static std::atomic<bool> s_mount_takes_long = false;  // Until it is false again

SD_Result SD_Retry() {
    s_retries++;
    while (s_mount_takes_long) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::lock_guard<std::mutex> lock(s_mutex);
    s_card = s_retry == SD_READY;
    return s_retry;
}

static PlayerSaved s_store;
static int s_position_saves = 0;

PlayerSaved PlayerStore_Load() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_store;
}
bool PlayerStore_SaveSong(const std::string& list, const std::string& song) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_store.list = list;
    s_store.song = song;
    return true;
}
bool PlayerStore_SavePosition(uint32_t seconds) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_store.position = seconds;
    s_position_saves++;
    return true;
}

static std::map<std::string, int32_t> s_stored;

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char* key, int32_t* value) {
    std::lock_guard<std::mutex> lock(s_mutex);
    const auto found = s_stored.find(key);
    if (found != s_stored.end()) {
        *value = found->second;
    }
    return found != s_stored.end();
}
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char*, int32_t) { return true; }
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}

bool Service_StartTaskInPsram(const char* name, void (*run)(), uint32_t stack_bytes, unsigned priority) {
    return Service_StartTask(name, run, stack_bytes, priority);
}

// ---- Helpers ----

static void Sleep(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

static bool Wait_For(const std::function<bool()>& done, int ms = 3000) {
    for (int waited = 0; waited < ms; waited += 10) {
        if (done()) {
            return true;
        }
        Sleep(10);
    }
    return done();
}

static int Plays() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_plays;
}

static std::string Path() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_path;
}

static uint32_t Start_Ms() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_start_ms;
}

static bool Paused() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_paused;
}

static PlayerSaved Saved() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_store;
}

// The song plays up to here
static void Sound(uint32_t position_ms) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_file.sound = true;
    s_file.position_ms = position_ms;
}

static bool Is(PlayerState state, uint32_t song) {
    return Wait_For([=] { return Player_Status().state == state && Player_Status().song == song; });
}

static bool At(uint32_t seconds) {
    return Wait_For([=] { return Player_Status().position == seconds; });
}

// The song comes to its end, and the player does what comes next
static void End_Song() {
    Sound(100);
    const int plays = Plays();
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_file.ended = true;
    }
    CHECK(Wait_For([plays] { return Plays() > plays || Player_Status().state == PLAYER_STOPPED; }));
    Sleep(200);  // It publishes the status a moment after it starts the next song
}

// Takes the messages that are waiting, as the screen would, and returns their titles
static std::vector<std::string> Messages() {
    std::vector<std::string> titles;
    Message message;
    while (Messages_Next(&message)) {
        titles.push_back(message.title);
        Messages_Closed(message.number, false);
    }
    return titles;
}

static void Double_Press() {
    Event event = {EVENT_BUTTON, {}};
    event.button = {BUTTON_BOOT, PRESS_DOUBLE};
    Events_Publish(event);
}

// ---- The queue ----

static std::vector<uint32_t> Round(PlayQueue& queue, RepeatMode repeat) {
    std::vector<uint32_t> played = {queue.Current()};
    for (size_t i = 1; i < queue.Size(); i++) {
        CHECK(queue.Next(repeat));
        played.push_back(queue.Current());
    }
    return played;
}

static bool Each_Once(std::vector<uint32_t> played, const PlayQueue::Songs& songs) {
    std::sort(played.begin(), played.end());
    return std::equal(played.begin(), played.end(), songs.begin(), songs.end());
}

static void Test_Queue_In_Order() {
    printf("The queue plays the list from the chosen song, and stops at its end unless repeat is on\n");
    PlayQueue queue(1);
    CHECK(queue.Empty() && queue.Current() == 0);
    CHECK(!queue.Next(REPEAT_ALL) && !queue.Previous(REPEAT_ALL));

    queue.Set({10, 20, 30}, 1, false);
    CHECK(queue.Current() == 20);
    CHECK(queue.Next(REPEAT_OFF) && queue.Current() == 30);
    CHECK(!queue.Next(REPEAT_OFF));
    CHECK(queue.Current() == 10);  // Back at the start
    CHECK(!queue.Previous(REPEAT_OFF) && queue.Current() == 10);
    CHECK(queue.Previous(REPEAT_ALL) && queue.Current() == 30);
    CHECK(queue.Next(REPEAT_ALL) && queue.Current() == 10);
    queue.Set({10, 20, 30}, PlayQueue::ANY, false);
    CHECK(queue.Current() == 10);
}

static void Test_Queue_Shuffle() {
    printf("With shuffle every song plays once before any repeats\n");
    PlayQueue::Songs songs;
    for (uint32_t id = 1; id <= 50; id++) {
        songs.push_back(id);
    }
    bool mixed = false;
    for (uint32_t seed = 1; seed <= 200; seed++) {
        PlayQueue queue(seed);
        queue.Set(songs, seed % songs.size(), true);
        CHECK(queue.Current() == songs[seed % songs.size()]);
        const std::vector<uint32_t> first = Round(queue, REPEAT_OFF);
        CHECK(Each_Once(first, songs));
        mixed = mixed || !std::is_sorted(first.begin(), first.end());
        // The next round with repeat, and after the end without it
        CHECK(queue.Next(REPEAT_ALL));
        CHECK(Each_Once(Round(queue, REPEAT_ALL), songs));
        CHECK(!queue.Next(REPEAT_OFF));
        CHECK(Each_Once(Round(queue, REPEAT_OFF), songs));
    }
    CHECK(mixed);

    PlayQueue queue(7);
    for (const size_t count : {1, 2, 3}) {
        queue.Set(PlayQueue::Songs(songs.begin(), songs.begin() + count), 0, true);
        CHECK(Each_Once(Round(queue, REPEAT_OFF), PlayQueue::Songs(songs.begin(), songs.begin() + count)));
    }

    printf("Shuffle on and off keeps the current song\n");
    queue.Set(songs, 10, false);
    queue.SetShuffle(true);
    CHECK(queue.Current() == 11);
    CHECK(Each_Once(Round(queue, REPEAT_OFF), songs));
    const uint32_t here = queue.Current();
    queue.SetShuffle(false);
    CHECK(queue.Current() == here);
    CHECK(!queue.Next(REPEAT_OFF) || queue.Current() == here + 1);
}

static void Test_Queue_Play_Next() {
    printf("Play next adds a song after the current one\n");
    PlayQueue queue(1);
    queue.PlayNext(5);
    CHECK(queue.Current() == 5 && queue.Size() == 1);
    queue.Set({1, 2, 3}, 0, false);
    queue.PlayNext(9);
    queue.PlayNext(8);  // Comes before the one added earlier
    CHECK((Round(queue, REPEAT_OFF) == std::vector<uint32_t>{1, 8, 9, 2, 3}));
    queue.Set({1, 2, 3}, 0, false);
    queue.PlayNext(3);  // Also one that is in the list
    CHECK((Round(queue, REPEAT_OFF) == std::vector<uint32_t>{1, 3, 2, 3}));

    queue.Set({1, 2, 3, 4, 5}, 0, true);
    queue.PlayNext(9);
    queue.SetShuffle(false);  // It stays
    CHECK((Round(queue, REPEAT_OFF) == std::vector<uint32_t>{1, 9, 2, 3, 4, 5}));
    queue.Set({1, 2, 3, 4, 5}, 0, true);
    queue.PlayNext(4);  // Moved, so that it does not play twice
    CHECK(queue.Size() == 5);
    CHECK(queue.Next(REPEAT_OFF) && queue.Current() == 4);
}

// ---- The service, in real time ----

static void Test_Play() {
    printf("Plays the chosen list from the chosen song, also with a long path\n");
    static EventInbox inbox("test", {EVENT_PLAYER});
    CHECK(Player_Status().state == PLAYER_STOPPED);
    Player_Play(1, 3);
    CHECK(Is(PLAYER_PLAYING, 3));
    CHECK(Path() == LONG_PATH && Start_Ms() == 0);
    CHECK(Player_Status().seconds == 200 && Player_Status().playlist == 1);
    CHECK(Saved().song == LONG_PATH && Saved().list == "/Jazz" && Saved().position == 0);
    Event event;
    CHECK(inbox.Receive(&event, 1000));
    while (inbox.Receive(&event, 100)) {
    }
    Sound(2500);
    CHECK(At(2));
    CHECK(inbox.Receive(&event, 1000));
    CHECK(event.player.position == 2 && event.player.state == PLAYER_PLAYING && event.player.song == 3);
}

static void Test_Previous_Next() {
    printf("Previous goes back one, and after 3 seconds restarts the song\n");
    Player_Previous();
    CHECK(Is(PLAYER_PLAYING, 2));
    Sound(3000);
    CHECK(At(3));
    Player_Previous();
    CHECK(Is(PLAYER_PLAYING, 1));
    Sound(3200);
    CHECK(At(3));
    const int plays = Plays();
    Player_Previous();
    CHECK(Wait_For([plays] { return Plays() == plays + 1; }));
    CHECK(Start_Ms() == 0 && Path() == "/Jazz/1.mp3");
    Player_Previous();  // There is none before, and repeat is off
    CHECK(Wait_For([plays] { return Plays() == plays + 2; }));
    CHECK(Player_Status().song == 1);
    Player_Next();
    CHECK(Is(PLAYER_PLAYING, 2));
}

static void Test_Pause_Seek() {
    printf("Pause holds the sound, and seek jumps in the song\n");
    Sound(5000);
    CHECK(At(5));
    const int plays = Plays();
    Player_Pause();
    CHECK(Is(PLAYER_PAUSED, 2));
    CHECK(Paused() && Saved().position == 5);
    Player_Resume();
    CHECK(Is(PLAYER_PLAYING, 2));
    CHECK(!Paused() && Plays() == plays);  // Not opened again

    Player_Seek(90);
    CHECK(At(90));
    CHECK(Start_Ms() == 90000 && Plays() == plays + 1 && Player_Status().state == PLAYER_PLAYING);
    CHECK(Saved().position == 90);
    Player_Seek(5000);  // Past the end
    CHECK(At(199));
    CHECK(Start_Ms() == 199000);

    Player_Toggle();
    CHECK(Is(PLAYER_PAUSED, 2));
    Player_Seek(40);
    CHECK(At(40));
    CHECK(Player_Status().state == PLAYER_PAUSED && !Audio_IsCurrent(s_file_source));  // The file is closed
    CHECK(Saved().position == 40);
    const int before = Plays();
    Player_Toggle();
    CHECK(Is(PLAYER_PLAYING, 2));
    CHECK(Plays() == before + 1 && Start_Ms() == 40000);
    Player_Pause();
    Player_Next();  // Stays paused
    CHECK(Is(PLAYER_PAUSED, 3));
    CHECK(Player_Status().position == 0 && !Audio_IsCurrent(s_file_source));
    Player_Resume();
    CHECK(Is(PLAYER_PLAYING, 3));
}

static void Test_End_And_Repeat() {
    printf("The next song follows, the list stops at its end, and repeat one and all\n");
    Player_Play(2, 6);
    CHECK(Is(PLAYER_PLAYING, 6) && Player_Status().playlist == 2);
    End_Song();
    CHECK(Is(PLAYER_PLAYING, 7));
    Player_SetRepeat(REPEAT_ONE);
    End_Song();
    CHECK(Is(PLAYER_PLAYING, 7) && Start_Ms() == 0);
    Player_Next();  // The button for the next song still goes on
    CHECK(Is(PLAYER_PLAYING, 8));
    Player_SetRepeat(REPEAT_OFF);
    CHECK(Player_Status().seconds == 0);  // Its length is not known
    End_Song();
    CHECK(Is(PLAYER_STOPPED, 6));
    CHECK(Player_Status().position == 0 && Saved().song == "/Pop/6.mp3");
    Player_Resume();  // From the start
    CHECK(Is(PLAYER_PLAYING, 6));
    Player_SetRepeat(REPEAT_ALL);
    End_Song();
    End_Song();
    End_Song();
    CHECK(Is(PLAYER_PLAYING, 6));
    Player_Previous();
    CHECK(Is(PLAYER_PLAYING, 8));
    Player_SetRepeat(REPEAT_OFF);
}

static void Test_Shuffle_And_Queue() {
    printf("Shuffle plays every song once, and play next comes first\n");
    Player_SetShuffle(true);
    Player_Play(LIBRARY_ALL_SONGS, 4);
    CHECK(Is(PLAYER_PLAYING, 4) && Player_Status().playlist == LIBRARY_ALL_SONGS);
    std::set<uint32_t> played = {4};
    for (int i = 0; i < 7; i++) {
        End_Song();
        played.insert(Player_Status().song);
        CHECK(Player_Status().state == PLAYER_PLAYING);
    }
    CHECK(played.size() == 8);
    End_Song();
    CHECK(Player_Status().state == PLAYER_STOPPED);
    Player_SetShuffle(false);

    Player_Play(1, 1);
    CHECK(Is(PLAYER_PLAYING, 1));
    Player_PlayNext(7);
    End_Song();
    CHECK(Is(PLAYER_PLAYING, 7));
    End_Song();
    CHECK(Is(PLAYER_PLAYING, 2));
}

static void Test_Unplayable() {
    printf("A song that cannot be played is skipped with a message, and 5 in a row stop it\n");
    Messages();
    s_broken = {"/Jazz/2.mp3"};
    Player_Play(1, 1);
    CHECK(Is(PLAYER_PLAYING, 1));
    End_Song();
    CHECK(Is(PLAYER_PLAYING, 3));
    CHECK((Messages() == std::vector<std::string>{"Song skipped"}));

    Sleep(2100);  // Or the message counts as a repeat
    s_broken = {"/Jazz/1.mp3", "/Jazz/2.mp3", LONG_PATH, "/Jazz/4.mp3", "/Jazz/5.mp3"};
    Player_SetRepeat(REPEAT_ONE);  // Must not try the same one again and again
    const int plays = Plays();
    Player_Play(1, 1);
    CHECK(Wait_For([plays] { return Plays() == plays + 5; }));
    CHECK(Is(PLAYER_STOPPED, 5));
    Sleep(300);
    CHECK(Plays() == plays + 5);
    const std::vector<std::string> titles = Messages();
    CHECK(std::count(titles.begin(), titles.end(), "Music stopped") == 1);
    Player_SetRepeat(REPEAT_OFF);

    // With a song that works in between, they do not add up
    s_broken = {"/Jazz/2.mp3", "/Jazz/4.mp3"};
    Player_Play(1, 1);
    CHECK(Is(PLAYER_PLAYING, 1));
    End_Song();
    CHECK(Is(PLAYER_PLAYING, 3));
    End_Song();
    CHECK(Is(PLAYER_PLAYING, 5));
    s_broken = {};
    Sleep(2100);
    Messages();

    printf("A position that cannot be played is tried from the start\n");
    Player_Seek(100);
    CHECK(At(100));
    const int before = Plays();
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_file.ended = true;
    }
    CHECK(Wait_For([before] { return Plays() == before + 1; }));
    CHECK(Start_Ms() == 0 && Player_Status().song == 5);
    CHECK(Messages().empty());
}

static void Test_Stuck() {
    printf("A song that gives no sound for 20 seconds is skipped\n");
    Player_Play(1, 1);
    CHECK(Is(PLAYER_PLAYING, 1));
    Sleep(19000);
    CHECK(Player_Status().song == 1);
    CHECK(Wait_For([] { return Player_Status().song == 2; }, 3000));
    CHECK((Messages() == std::vector<std::string>{"Song skipped"}));
}

static void Test_Saves_While_Playing() {
    printf("The position is saved every 10 seconds, not all the time\n");
    Player_Play(1, 1);
    CHECK(Is(PLAYER_PLAYING, 1));
    const int saves = s_position_saves;
    for (uint32_t ms = 1000; ms <= 11000; ms += 1000) {
        Sound(ms);
        Sleep(1000);
    }
    CHECK(Saved().position >= 9);
    CHECK(s_position_saves - saves <= 2);
}

static void Test_Other_Sound() {
    printf("The radio or another sound pauses the music, which keeps its place\n");
    Player_Play(1, 2);
    CHECK(Is(PLAYER_PLAYING, 2));
    Sound(33000);
    CHECK(At(33));
    Radio_Play(1);
    CHECK(Is(PLAYER_PAUSED, 2));
    CHECK(Saved().position == 33);
    const int stops = s_stops;
    Sleep(300);
    CHECK(Audio_IsCurrent(s_other_source) && s_stops == stops);  // The radio is left alone
    const int plays = Plays();
    Player_Resume();
    CHECK(Is(PLAYER_PLAYING, 2));
    CHECK(Plays() == plays + 1 && Start_Ms() == 33000);
    Radio_Stop();

    // As at a shutdown, or the speaker test
    Sound(40000);
    AudioFile_Choose("/beep.wav");
    CHECK(Is(PLAYER_PAUSED, 2));
}

// As End_Song, when nothing plays after it
static void End_Song_And_Stop() {
    Sound(100);
    std::lock_guard<std::mutex> lock(s_mutex);
    s_file.ended = true;
}

static void Test_Stop_After_Song() {
    printf("It pauses after the song, once, at the start of the next one\n");
    CHECK(!Player_StopsAfterSong());
    Player_Play(1, 1);
    CHECK(Is(PLAYER_PLAYING, 1));
    Player_StopAfterSong(true);
    Player_Next();  // Whichever song plays then
    CHECK(Is(PLAYER_PLAYING, 2) && Player_StopsAfterSong());
    Player_Pause();
    CHECK(Is(PLAYER_PAUSED, 2));
    Player_Resume();
    CHECK(Is(PLAYER_PLAYING, 2) && Player_StopsAfterSong());
    const int plays = Plays();
    End_Song_And_Stop();
    CHECK(Is(PLAYER_PAUSED, 3));
    CHECK(!Player_StopsAfterSong() && Player_Status().position == 0 && Saved().song == LONG_PATH);
    Sleep(300);
    CHECK(Plays() == plays);
    Player_Resume();
    CHECK(Is(PLAYER_PLAYING, 3) && Start_Ms() == 0);
    End_Song();
    CHECK(Is(PLAYER_PLAYING, 4));

    Player_StopAfterSong(true);
    Player_StopAfterSong(false);  // Never mind
    End_Song();
    CHECK(Is(PLAYER_PLAYING, 5));

    Player_SetRepeat(REPEAT_ONE);
    Player_StopAfterSong(true);
    End_Song_And_Stop();
    CHECK(Is(PLAYER_PAUSED, 5) && At(0));
    Player_SetRepeat(REPEAT_OFF);
    Player_Resume();
    CHECK(Is(PLAYER_PLAYING, 5));
    Player_StopAfterSong(true);
    End_Song();  // The last one
    CHECK(Is(PLAYER_STOPPED, 1) && !Player_StopsAfterSong());

    // As LibraryScreen starts songs. It holds for another one that is chosen meanwhile, and "Play next" waits after it
    Player_Play(LIBRARY_ALL_SONGS, 4);
    CHECK(Is(PLAYER_PLAYING, 4));
    Player_StopAfterSong(true);
    Player_Play(LIBRARY_ALL_SONGS, 2);
    Player_PlayNext(7);
    CHECK(Is(PLAYER_PLAYING, 2) && Player_StopsAfterSong());
    End_Song_And_Stop();
    CHECK(Is(PLAYER_PAUSED, 7) && At(0) && !Player_StopsAfterSong());
}

static void Test_Pause_All() {
    printf("Pausing whatever plays, which a double press starts again\n");
    Player_Play(1, 2);
    CHECK(Is(PLAYER_PLAYING, 2));
    Player_PauseAll();
    CHECK(Is(PLAYER_PAUSED, 2) && Paused());
    Player_PauseAll();  // Nothing plays
    Sleep(200);
    CHECK(Player_Status().state == PLAYER_PAUSED && Radio_Status().state == RADIO_STOPPED);
    Double_Press();
    CHECK(Is(PLAYER_PLAYING, 2) && !Paused());

    Radio_Play(1);
    CHECK(Is(PLAYER_PAUSED, 2));
    const int radio_plays = s_radio_plays;
    Player_PauseAll();
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_STOPPED; }));
    Double_Press();
    CHECK(Wait_For([radio_plays] { return s_radio_plays == radio_plays + 1; }));
    Double_Press();  // The user stops it, and then the sleep timer ends
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_STOPPED; }));
    Player_PauseAll();
    Sleep(200);
    const int plays = Plays();
    Double_Press();
    CHECK(Wait_For([radio_plays] { return s_radio_plays == radio_plays + 2; }) && Plays() == plays);
    Player_PauseAll();
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_STOPPED; }));
    Player_Resume();  // The music was asked for, so a double press is about that again
    CHECK(Is(PLAYER_PLAYING, 2));
    Double_Press();
    CHECK(Is(PLAYER_PAUSED, 2));

    Radio_Play(1);
    Player_PauseAll();
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_STOPPED; }));
    Remove_Stations();  // So there is only the music to go on with
    Double_Press();
    CHECK(Is(PLAYER_PLAYING, 2) && s_radio_plays == radio_plays + 3);
}

static void Test_Button() {
    printf("A double press plays and pauses\n");
    Player_Play(1, 2);
    CHECK(Is(PLAYER_PLAYING, 2));
    Double_Press();
    CHECK(Is(PLAYER_PAUSED, 2) && Paused());
    Double_Press();
    CHECK(Is(PLAYER_PLAYING, 2));
    Event ringing = {EVENT_BUTTON, {}};
    ringing.button = {BUTTON_BOOT, PRESS_DOUBLE, true};  // Only ends what rings
    Events_Publish(ringing);
    Sleep(500);
    CHECK(Is(PLAYER_PLAYING, 2) && !Paused());
    Event single = {EVENT_BUTTON, {}};
    single.button = {BUTTON_BOOT, PRESS_SINGLE};
    Events_Publish(single);
    Sleep(300);
    CHECK(Player_Status().state == PLAYER_PLAYING);

    printf("While the radio plays, it stops and starts the radio\n");
    Radio_Play(2);
    CHECK(Is(PLAYER_PAUSED, 2));
    const int plays = Plays();
    const int radio_plays = s_radio_plays;
    Double_Press();
    CHECK(Wait_For([] { return Radio_Status().state == RADIO_STOPPED; }));
    Double_Press();
    CHECK(Wait_For([radio_plays] { return s_radio_plays == radio_plays + 1; }));
    CHECK(Radio_Status().station == 2 && Plays() == plays);
    Radio_Stop();
    Double_Press();
    CHECK(Is(PLAYER_PLAYING, 2));
}

static void Test_Card() {
    printf("Removing the card stops the music, and putting it back scans it again\n");
    Sleep(2100);
    Messages();
    Player_Play(1, 3);
    CHECK(Is(PLAYER_PLAYING, 3));
    Sound(12000);
    CHECK(At(12));
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_card = false;
    }
    CHECK(Is(PLAYER_STOPPED, 3));
    CHECK(!Audio_IsCurrent(s_file_source));
    CHECK((Messages() == std::vector<std::string>{"SD card removed"}));
    CHECK(Saved().position == 12);
    Player_Resume();
    Sleep(300);
    CHECK(Player_Status().state == PLAYER_STOPPED);
    CHECK((Messages() == std::vector<std::string>{"No SD card"}));

    const int rescans = s_rescans;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_retry = SD_UNREADABLE;
    }
    Sleep(7000);
    CHECK((Messages() == std::vector<std::string>{"Cannot read card"}));  // Once, however often it is tried
    CHECK(Player_Status().card == STORAGE_CARD_UNREADABLE);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_retry = SD_READY;
    }
    CHECK(Wait_For([rescans] { return s_rescans == rescans + 1; }, 5000));
    Player_Resume();
    CHECK(Is(PLAYER_PLAYING, 3));
    CHECK(Start_Ms() == 12000);

    printf("Also when the song ends before the card is missed\n");
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_card = false;
        s_file.ended = true;
        s_retry = SD_NO_CARD;
    }
    CHECK(Is(PLAYER_STOPPED, 3));
    CHECK((Messages() == std::vector<std::string>{"SD card removed"}));
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_retry = SD_READY;
    }
    CHECK(Wait_For([rescans] { return s_rescans == rescans + 2; }, 5000));

    printf("Removing it while the music is stopped is told too\n");
    CHECK(Player_Status().state == PLAYER_STOPPED && Player_Status().card == STORAGE_CARD_READY);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_card = false;
        s_retry = SD_NO_CARD;
    }
    CHECK(Wait_For([] { return Player_Status().card == STORAGE_CARD_NONE; }));
    Event event;
    CHECK(Events_Latest(EVENT_PLAYER, &event) && event.player.card == STORAGE_CARD_NONE);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_retry = SD_READY;
    }
    CHECK(Wait_For([] { return Player_Status().card == STORAGE_CARD_READY; }, 5000));
    CHECK((Messages().empty()));
}

static void Take_Card_Out() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_card = false;
    s_retry = SD_NO_CARD;
}

static void Put_Card_In() {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_retry = SD_READY;
}

static void Test_Card_In_Use() {
    printf("No card is mounted while something still has a file of the old one open\n");
    Sleep(2100);
    Messages();
    Player_Play(1, 1);
    CHECK(Is(PLAYER_PLAYING, 1));
    const int rescans = s_rescans;
    {
        const CardUse upload;  // Such as one that waits 30 seconds for the rest of a file
        Take_Card_Out();
        CHECK(Is(PLAYER_STOPPED, 1));
        Put_Card_In();
        const int retries = s_retries;
        Sleep(7000);
        CHECK(s_retries == retries && s_rescans == rescans);
    }
    CHECK(Wait_For([rescans] { return s_rescans == rescans + 1; }, 5000));

    printf("While one is mounted, nothing opens a file\n");
    Take_Card_Out();
    Sleep(1200);
    s_mount_takes_long = true;
    const int retries = s_retries;
    CHECK(Wait_For([retries] { return s_retries > retries; }, 5000));
    std::atomic<bool> opened = false;
    std::thread other([&opened] {
        const CardUse use;
        opened = true;
    });
    Sleep(200);
    CHECK(!opened);
    s_mount_takes_long = false;
    other.join();
    CHECK(opened);
    Put_Card_In();
    CHECK(Wait_For([rescans] { return s_rescans == rescans + 2; }, 5000));
    Sleep(2100);
    Messages();
}

// The end of a run, because it is for good. As PowerService.cpp does it: the player first, then the sound
static void Test_Shutdown() {
    printf("A shutdown keeps the place, and after it the player leaves the card alone\n");
    Player_Play(1, 2);
    CHECK(Is(PLAYER_PLAYING, 2));
    Sound(50000);
    CHECK(At(50));
    Player_LeaveCard();
    Audio_StopIf(s_file_source);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_file.ended = true;  // As the file source does once it was told to leave
        s_file.sound = false;
    }
    CHECK(Wait_For([] { return Player_HasLeftCard(); }));
    CHECK(Is(PLAYER_PAUSED, 2));
    CHECK(Saved().position == 50 && Saved().song == "/Jazz/2.mp3");
    Take_Card_Out();  // Also what closing it looks like
    Put_Card_In();
    const int retries = s_retries;
    const int rescans = s_rescans;
    const int chosen = s_chosen_times;
    const int plays = Plays();
    Messages();
    Player_Resume();
    Player_Toggle();
    Player_Next();
    Player_Previous();
    Player_Seek(10);
    Player_Play(2, 6);
    Player_PlayNext(7);
    Double_Press();
    Publish_Library(false, 8);
    Sleep(7000);
    CHECK(s_retries == retries && s_rescans == rescans);
    CHECK(s_chosen_times == chosen && Plays() == plays);
    CHECK(Messages().empty());
    CHECK(Player_Status().state == PLAYER_PAUSED && Player_Status().song == 2);
    CHECK(Saved().position == 50);
}

// A shutdown that comes while a card is being mounted
static void Test_Shutdown_While_Mounting() {
    printf("A shutdown waits for a card that is being mounted, and the card is not scanned then\n");
    CHECK(Settings_Start());
    s_card = false;
    CHECK(Player_Start());
    Publish_Library(false, 0);
    s_mount_takes_long = true;
    Put_Card_In();
    CHECK(Wait_For([] { return s_retries == 1; }, 5000));
    Player_LeaveCard();
    Sleep(300);
    CHECK(!Player_HasLeftCard());
    s_mount_takes_long = false;
    CHECK(Wait_For([] { return Player_HasLeftCard(); }));
    Sleep(4000);
    CHECK(s_retries == 1 && s_rescans == 0);
    CHECK(Plays() == 0);
}

static void Test_Commands() {
    printf("The developer commands\n");
    CHECK(!PlayerCommands_Handle("radio play 1"));
    CHECK(!PlayerCommands_Handle("musical"));
    CHECK(PlayerCommands_Handle("music play 3 2"));
    CHECK(Is(PLAYER_PLAYING, 7));
    PlayerCommands_Handle("music seek 30");
    CHECK(At(30));
    PlayerCommands_Handle("music pause");
    CHECK(Is(PLAYER_PAUSED, 7));
    PlayerCommands_Handle("music play");
    CHECK(Is(PLAYER_PLAYING, 7));
    PlayerCommands_Handle("music next");
    CHECK(Is(PLAYER_PLAYING, 8));
    PlayerCommands_Handle("music previous");
    CHECK(Is(PLAYER_PLAYING, 7));
    PlayerCommands_Handle("music add 2 1");
    PlayerCommands_Handle("music next");
    CHECK(Is(PLAYER_PLAYING, 1));
    PlayerCommands_Handle("music repeat all");
    PlayerCommands_Handle("music shuffle on");
    CHECK(Wait_For([] { return Player_Status().repeat == REPEAT_ALL && Player_Status().shuffle; }));
    PlayerCommands_Handle("music play 9");
    PlayerCommands_Handle("music play 2 99");
    Sleep(300);
    CHECK(Player_Status().song == 1);
    PlayerCommands_Handle("music list");
    PlayerCommands_Handle("music list 2");
    PlayerCommands_Handle("music status");
    PlayerCommands_Handle("music");
    PlayerCommands_Handle("music repeat off");
    PlayerCommands_Handle("music shuffle off");
    PlayerCommands_Handle("music toggle");
    CHECK(Is(PLAYER_PAUSED, 1));
}

// ---- After a restart ----

static void Test_Restart() {
    printf("After a restart it is paused at the same song and position, with the same shuffle and repeat\n");
    s_stored["shuffle"] = 1;
    s_stored["repeat"] = REPEAT_ALL;
    s_store = {"/Jazz", LONG_PATH, 77};
    CHECK(Settings_Start());
    CHECK(Player_Start());
    CHECK(Player_Status().state == PLAYER_PAUSED);

    // The library is still loading
    Publish_Library(true, 0);
    for (int i = 0; i < 3; i++) {  // Play, not after all, and play
        Double_Press();
        Sleep(200);
    }
    CHECK(Saved().song == LONG_PATH && Saved().position == 77);

    Publish_Library(true, 3);
    CHECK(Is(PLAYER_PLAYING, 3));  // Because play was asked for meanwhile
    CHECK(Path() == LONG_PATH && Start_Ms() == 77000);
    const PlayerEvent status = Player_Status();
    CHECK(status.shuffle && status.repeat == REPEAT_ALL && status.seconds == 200 && status.playlist == 1);
    Publish_Library(false, 8);
    Sleep(300);
    CHECK(Player_Status().song == 3);

    // The queue is the list it came from
    std::set<uint32_t> played = {3};
    for (int i = 0; i < 4; i++) {
        End_Song();
        played.insert(Player_Status().song);
    }
    CHECK((played == std::set<uint32_t>{1, 2, 3, 4, 5}));
}

static void Test_Restart_Paused() {
    printf("It makes no sound until asked\n");
    s_store = {"", "/Pop/7.mp3", 30};
    CHECK(Settings_Start());
    s_card = false;  // And the card may be put in later
    CHECK(Player_Start());
    Publish_Library(false, 0);
    Sleep(300);
    CHECK(Player_Status().state == PLAYER_PAUSED && Player_Status().song == 0);
    Player_Resume();
    Sleep(300);
    CHECK(Plays() == 0 && Saved().position == 30);
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_retry = SD_READY;
    }
    CHECK(Wait_For([] { return s_rescans == 1; }, 5000));
    Publish_Library(false, 8);
    CHECK(Is(PLAYER_PAUSED, 7));
    CHECK(At(30));
    Sleep(300);
    CHECK(Plays() == 0);
    Player_Resume();
    CHECK(Is(PLAYER_PLAYING, 7));
    CHECK(Start_Ms() == 30000);
}

static void Test_Restart_Song_Gone() {
    printf("A saved song that is gone is forgotten\n");
    s_store = {"/Jazz", "/Jazz/gone.mp3", 30};
    CHECK(Settings_Start());
    CHECK(Player_Start());
    Publish_Library(false, 8);
    CHECK(Is(PLAYER_STOPPED, 0));
    Player_Resume();  // Nothing to go on with, so all songs
    CHECK(Is(PLAYER_PLAYING, 1));
    CHECK(Start_Ms() == 0);
}

int main(int argc, char** argv) {
    g_started = true;
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "restart") {
        Test_Restart();
    } else if (mode == "restart_paused") {
        Test_Restart_Paused();
    } else if (mode == "restart_gone") {
        Test_Restart_Song_Gone();
    } else if (mode == "shutdown_mounting") {
        Test_Shutdown_While_Mounting();
    } else if (mode == "early_shutdown") {  // Before the player service
        Player_LeaveCard();
        CHECK(Player_HasLeftCard());
    } else {
        Test_Queue_In_Order();
        Test_Queue_Shuffle();
        Test_Queue_Play_Next();
        CHECK(Settings_Start());
        Publish_Library(false, 8);
        CHECK(Player_Start());
        Test_Play();
        Test_Previous_Next();
        Test_Pause_Seek();
        Test_End_And_Repeat();
        Test_Shuffle_And_Queue();
        Test_Unplayable();
        Test_Stuck();
        Test_Saves_While_Playing();
        Test_Other_Sound();
        Test_Button();
        Test_Stop_After_Song();
        Test_Pause_All();
        Test_Card();
        Test_Card_In_Use();
        Test_Commands();
        Test_Shutdown();
    }
    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The service's tasks never end
}
