// Tests that files play completely and in order, also when they are changed quickly, with a pretend decoder and card.
// See CMakeLists.txt for how to run them.
#include "Audio.h"
#include "AudioFile.h"
#include "CardUse.h"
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

// Reads until there is no more, and returns the values of the first and last frame and how many there were
struct Heard {
    int32_t first = 0;
    int32_t last = 0;
    size_t frames = 0;
};

static Heard Read_Up_To(size_t most_frames) {
    static int32_t samples[360 * 2];
    AudioSource& source = AudioFile_Source();
    Heard heard;
    for (int waited = 0; heard.frames < most_frames && waited < 6000;) {
        const uint32_t rate = source.SampleRate();
        const size_t frames = rate == 0 ? 0 : source.Read(samples, std::min<size_t>(360, most_frames - heard.frames));
        if (frames > 0) {
            heard.first = heard.frames == 0 ? samples[0] : heard.first;
            heard.last = samples[(frames - 1) * 2];
            heard.frames += frames;
        } else if (source.Finished()) {
            break;
        } else {
            Sleep(1);
            waited++;
        }
    }
    return heard;
}

static void Test_Position_And_Pause() {
    printf("The position, pause and the end of a file\n");
    AudioSource& source = AudioFile_Source();
    uint32_t attempt = AudioFile_Choose("/long.mp3", 0, 100);
    CHECK(AudioFile_FileStatus().chosen == attempt && AudioFile_FileStatus().attempt != attempt);  // Not started yet
    CHECK(source.Start());
    CHECK(AudioFile_FileStatus().attempt == attempt && !AudioFile_FileStatus().sound);
    CHECK(Read_Up_To(96000).frames == 96000);
    FileStatus status = AudioFile_FileStatus();
    CHECK(status.sound && !status.ended && status.seconds == 100);
    CHECK(status.position_ms >= 1998 && status.position_ms <= 2000);  // 2 s at 48000 Hz

    AudioFile_Pause(attempt, true);
    static int32_t samples[360 * 2];
    Sleep(50);
    CHECK(source.SampleRate() == 48000 && source.Read(samples, 360) == 0 && !source.Finished());
    CHECK(!CardMount().Allowed());  // A card that is put in waits until the file is closed
    AudioFile_Pause(attempt, false);
    const Heard after = Read_Up_To(48000);  // Goes on where it was
    CHECK(after.first == FAKE_FILES[0].first + 96000);
    CHECK(Read_Up_To(SIZE_MAX).frames == FAKE_FILES[0].frames - 144000);
    CHECK(source.Finished() && AudioFile_FileStatus().ended);
    source.Stop();
    CHECK(AudioFile_FileStatus().ended);  // Also once the audio task has stopped it
    for (int i = 0; i < 1000 && !CardMount().Allowed(); i++) {
        Sleep(1);
    }
    CHECK(CardMount().Allowed());

    printf("A pause of an earlier attempt does not hold the next one\n");
    AudioFile_Pause(attempt, true);
    attempt = AudioFile_Choose("/long.mp3", 0, 100);
    CHECK(source.Start());
    CHECK(!AudioFile_FileStatus().ended && !AudioFile_FileStatus().sound && AudioFile_FileStatus().position_ms == 0);
    CHECK(Read_Up_To(360).frames == 360);
    source.Stop();

    printf("Starting in the middle, without any sound from before the jump\n");
    attempt = AudioFile_Choose("/long.mp3", 40000, 100);
    CHECK(source.Start());
    CHECK(AudioFile_FileStatus().position_ms == 40000);
    Heard heard = Read_Up_To(SIZE_MAX);
    CHECK(heard.first == FAKE_FILES[0].first + 80000 && heard.frames == 120000);
    CHECK(AudioFile_FileStatus().position_ms >= 42497);  // 120000 frames at 48000 Hz are 2.5 s
    source.Stop();

    printf("With the decoder's idea of the length, if none is given\n");
    AudioFile_Choose("/other.mp3", 50000);
    CHECK(source.Start());
    heard = Read_Up_To(SIZE_MAX);
    CHECK(heard.first == FAKE_FILES[1].first + 50000 && heard.frames == 50000);
    CHECK(AudioFile_FileStatus().seconds == 100);
    source.Stop();

    printf("A file that cannot jump plays from the start\n");
    AudioFile_Choose("/short.wav", 40000, 100);
    CHECK(source.Start());
    heard = Read_Up_To(SIZE_MAX);
    CHECK(heard.first == FAKE_FILES[2].first && heard.frames == FAKE_FILES[2].frames);
    CHECK(AudioFile_FileStatus().position_ms < 100);
    source.Stop();

    printf("A file that is missing ends without sound\n");
    attempt = AudioFile_Choose("/none.mp3", 5000, 100);
    CHECK(source.Start());
    CHECK(Read_Up_To(SIZE_MAX).frames == 0);
    CHECK(AudioFile_FileStatus().ended && !AudioFile_FileStatus().sound && AudioFile_FileStatus().attempt == attempt);
    source.Stop();
}

static void Test_Fading_Out() {
    printf("Files and streams fade out over the time given, and stay silent until the fade is ended\n");
    AudioSource& file = AudioFile_Source();
    AudioSource& stream = AudioFile_Stream();
    CHECK(file.Fade() == 1 && stream.Fade() == 1);
    AudioFile_FadeOut(std::chrono::milliseconds(1000));
    CHECK(file.Fade() > 0.8f && stream.Fade() > 0.8f);
    const auto start = std::chrono::steady_clock::now();
    float before = 1;
    bool half = false;
    while (before > 0) {
        const float now = file.Fade();
        const std::chrono::duration<float> passed = std::chrono::steady_clock::now() - start;
        CHECK(now <= before && passed.count() < 1.5f);
        if (passed.count() >= 1.5f) {
            break;
        }
        if (!half && now <= 0.25f) {  // A quarter of the voltage is half the volume
            half = true;
            CHECK(passed.count() > 0.4f && passed.count() < 0.8f);
        }
        before = now;
        Sleep(1);
    }
    CHECK(half && std::chrono::steady_clock::now() - start > std::chrono::milliseconds(900));
    Sleep(100);
    CHECK(file.Fade() == 0 && stream.Fade() == 0);
    AudioFile_EndFade();
    CHECK(file.Fade() == 1 && stream.Fade() == 1);
    AudioFile_FadeOut(std::chrono::milliseconds(0));  // At once
    Sleep(5);
    CHECK(file.Fade() == 0);
    AudioFile_EndFade();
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
    CHECK(CardMount().Allowed());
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
    CHECK(AudioFile_HasLeftCard() && CardMount().Allowed());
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

    Test_Position_And_Pause();
    Test_Fading_Out();
    Test_Streams();
    Test_Leaving_The_Card();

    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The tasks never end
}
