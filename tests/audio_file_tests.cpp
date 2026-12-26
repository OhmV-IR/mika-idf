// Tests that files play completely and in order, also when they are changed quickly, with a pretend decoder and card.
// See CMakeLists.txt for how to run them.
#include "Audio.h"
#include "AudioFile.h"
#include "Services.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

static int s_failures = 0;

#define CHECK(condition)                                                    \
    do {                                                                    \
        if (!(condition)) {                                                 \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition);  \
            s_failures++;                                                   \
        }                                                                   \
    } while (0)

const FakeFile FAKE_FILES[7] = {
    {"/long.mp3", 48000, 200000, 1000000},  // Far more than the buffer holds
    {"/other.mp3", 44100, 100000, 5000000},
    {"/short.wav", 8000, 500, 9000000},  // Less than it waits for before starting
    {"/rate.ogg", 48000, 60000, 1000000, 20000},
    {"/removed.mp3", 44100, 60000, 1000000, SIZE_MAX, 100000},  // The card is removed, or it is a WAV file that was cut off
    {"/slow.mp3", 44100, 60000, 1000000, SIZE_MAX, 0, 50000},  // Two slow reads, of which one is the last
    {"/slow_removed.mp3", 44100, 60000, 1000000, SIZE_MAX, 100, 55000},
};

// A name of 150 letters that take 2 bytes each, after 1 letter of 1 byte
static const std::string LONG_NAME = [] {
    std::string name = "a";
    for (int i = 0; i < 150; i++) {
        name += "\xC3\xA9";
    }
    return name;
}();

const FakeStream FAKE_STREAMS[4] = {
    {"http://radio/long", 0, "The Station", "Artist - Song"},
    {"https://radio/short", 2, LONG_NAME.c_str(), "HTTP/1.1 404 Not Found"},
    {"http://radio/refused", -1, "", ""},
    {"http://radio/other", 1, "Other Station", ""},
};
std::atomic<int> g_connects = 0;

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    std::thread(run).detach();
    return true;
}

static void Sleep(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

// Reads as the audio task does. Checks that every frame belongs to the file and that none is missing
static size_t Play(const FakeFile& file, size_t most_frames, AudioSource& source = AudioFile_Source()) {
    static int32_t samples[360 * 2];
    size_t played = 0;
    int waited = 0;
    while (played < most_frames && waited < 6000) {
        const uint32_t rate = source.SampleRate();
        const size_t frames = rate == 0 ? 0 : source.Read(samples, 360);
        if (frames > 0) {
            CHECK(rate == (played < file.rate_changes_at ? file.rate : FakeFile::LATER_RATE));
            CHECK(played >= file.rate_changes_at || played + frames <= file.rate_changes_at);  // Not both rates in one
            bool right = true;
            for (size_t i = 0; i < frames; i++) {
                right = right && samples[i * 2] == file.first + static_cast<int32_t>(played + i);
            }
            CHECK(right);
            played += frames;
        } else if (source.Finished()) {
            break;
        } else {
            Sleep(1);
            waited++;
        }
    }
    CHECK(waited < 6000);
    return played;
}

static void Choose_And_Start(const char* path) {
    AudioFile_Choose(path);
    CHECK(AudioFile_Source().Start());
}

// Waits until the file task has opened this attempt
static StreamStatus Opened(uint32_t attempt) {
    StreamStatus status = AudioFile_StreamStatus();
    for (int i = 0; i < 3000 && (status.attempt != attempt || status.state == STREAM_OPENING); i++) {
        Sleep(1);
        status = AudioFile_StreamStatus();
    }
    CHECK(status.attempt == attempt);
    return status;
}

static uint32_t Start_Stream(const char* url) {
    const uint32_t attempt = AudioFile_ChooseStream(url);
    CHECK(AudioFile_Stream().Start());
    return attempt;
}

static void Test_Streams() {
    AudioSource& source = AudioFile_Stream();

    printf("A stream, with the names that it sends\n");
    uint32_t attempt = Start_Stream("http://radio/long");
    StreamStatus status = Opened(attempt);
    CHECK(status.state == STREAM_OPEN);
    CHECK(status.station == "The Station");
    CHECK(status.title == "Artist - Song");
    CHECK(Play(FAKE_FILES[0], 100000, source) >= 100000);
    CHECK(AudioFile_StreamStatus().received >= 100000);
    CHECK(AudioFile_StreamStatus().state == STREAM_OPEN);
    source.Stop();

    printf("A stream that ends, with a long name and an error for a song\n");
    attempt = Start_Stream("https://radio/short");
    status = Opened(attempt);
    CHECK(status.station.size() == 199);  // Not cut in the middle of a letter
    CHECK(status.station == LONG_NAME.substr(0, 199));
    CHECK(status.title.empty());
    CHECK(Play(FAKE_FILES[2], SIZE_MAX, source) == FAKE_FILES[2].frames);
    CHECK(source.Finished());
    CHECK(AudioFile_StreamStatus().state == STREAM_ENDED);
    CHECK(AudioFile_StreamStatus().received == FAKE_FILES[2].frames);
    source.Stop();

    printf("A server that does not answer\n");
    attempt = Start_Stream("http://radio/refused");
    CHECK(Opened(attempt).state == STREAM_ENDED);
    CHECK(AudioFile_StreamStatus().station.empty());
    CHECK(AudioFile_StreamStatus().received == 0);
    CHECK(Play(FAKE_FILES[0], SIZE_MAX, source) == 0);
    CHECK(source.Finished());
    source.Stop();

    printf("No address, so nothing to connect to\n");
    const int connects = g_connects;
    attempt = Start_Stream("");
    CHECK(Opened(attempt).state == STREAM_ENDED);
    CHECK(g_connects == connects);
    source.Stop();

    printf("Changing between a file and streams\n");
    for (int i = 0; i < 20; i++) {
        Start_Stream(i % 2 == 0 ? "http://radio/long" : "http://radio/other");
        Play(FAKE_FILES[i % 2], 3600, source);
        source.Stop();
        Choose_And_Start("/other.mp3");
        CHECK(Play(FAKE_FILES[1], 3600) >= 3600);
        AudioFile_Source().Stop();
        Sleep(i % 3 * 3);
    }
    Choose_And_Start("/short.wav");
    CHECK(Play(FAKE_FILES[2], SIZE_MAX) == FAKE_FILES[2].frames);
    AudioFile_Source().Stop();
}

// Waits until no file is open
static bool Has_Left() {
    for (int i = 0; i < 3000 && !AudioFile_HasLeftCard(); i++) {
        Sleep(1);
    }
    return AudioFile_HasLeftCard();
}

// Last, because it is for good
static void Test_Leaving_The_Card() {
    printf("A shutdown closes the file in the middle, and opens no other\n");
    Choose_And_Start("/long.mp3");
    CHECK(Play(FAKE_FILES[0], 3600) >= 3600);
    AudioFile_LeaveCard();
    CHECK(Has_Left());
    // What was decoded can still be played, for the fade out, and then it ends
    const size_t rest = [] {
        static int32_t samples[360 * 2];
        size_t played = 0;
        for (int waited = 0; waited < 3000 && !AudioFile_Source().Finished();) {
            const size_t frames = AudioFile_Source().SampleRate() == 0 ? 0 : AudioFile_Source().Read(samples, 360);
            played += frames;
            if (frames == 0) {
                Sleep(1);
                waited++;
            }
        }
        return played;
    }();
    CHECK(rest >= 1440);  // More than the 30 ms of a fade out
    CHECK(rest < FAKE_FILES[0].frames - 3600);
    CHECK(AudioFile_Source().Finished());
    AudioFile_Source().Stop();

    Choose_And_Start("/short.wav");
    CHECK(Play(FAKE_FILES[2], SIZE_MAX) == 0);
    CHECK(AudioFile_Source().Finished());
    AudioFile_Source().Stop();
    const int connects = g_connects;
    Start_Stream("http://radio/long");
    Sleep(100);
    CHECK(g_connects == connects);
    CHECK(AudioFile_HasLeftCard());
}

int main(int argc, char**) {
    g_started = true;
    if (argc > 1) {  // A shutdown at the start of the device, before the audio service
        AudioFile_LeaveCard();
        CHECK(AudioFile_HasLeftCard());
        printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
        return s_failures == 0 ? 0 : 1;
    }
    CHECK(!AudioFile_Source().Start());  // Before it is ready
    CHECK(AudioFile_Init());

    printf("Whole files\n");
    for (const FakeFile& file : FAKE_FILES) {
        Choose_And_Start(file.path);
        printf("  %s\n", file.path);
        CHECK(Play(file, SIZE_MAX) == file.frames);  // Also when it ends too early or is slow
        CHECK(AudioFile_Source().Finished());
        AudioFile_Source().Stop();
    }

    printf("Changing in the middle, while the decoder waits for room\n");
    for (int i = 0; i < 40; i++) {
        const FakeFile& file = FAKE_FILES[i % 2];
        Choose_And_Start(file.path);
        CHECK(Play(file, 3600) >= 3600);
        Sleep(i % 4 * 10);
        AudioFile_Source().Stop();
        Sleep(i % 3 * 3);
    }

    printf("Changing before it even started\n");
    for (int i = 0; i < 100; i++) {
        Choose_And_Start(FAKE_FILES[i % 3].path);
        Sleep(i % 5);
        AudioFile_Source().Stop();
    }
    Choose_And_Start("/long.mp3");
    CHECK(Play(FAKE_FILES[0], SIZE_MAX) == FAKE_FILES[0].frames);
    AudioFile_Source().Stop();

    printf("A sample rate that changes after it was asked for\n");
    Choose_And_Start("/rate.ogg");
    CHECK(Play(FAKE_FILES[3], FAKE_FILES[3].rate_changes_at) == FAKE_FILES[3].rate_changes_at);
    Sleep(500);  // The decoder now goes on at the new rate, which SampleRate has not told yet
    static int32_t frame[2];
    CHECK(AudioFile_Source().Read(frame, 1) == 0);
    CHECK(AudioFile_Source().SampleRate() == FakeFile::LATER_RATE);
    CHECK(AudioFile_Source().Read(frame, 1) == 1);
    AudioFile_Source().Stop();

    printf("A file that is missing\n");
    Choose_And_Start("/none.mp3");
    CHECK(Play(FAKE_FILES[0], SIZE_MAX) == 0);
    CHECK(AudioFile_Source().Finished());
    AudioFile_Source().Stop();

    Test_Streams();
    Test_Leaving_The_Card();

    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The tasks never end
}
