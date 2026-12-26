// Tests for the sound: the mix to mono, the volume, changing source without clicks, and the service, with a pretend
// speaker. See CMakeLists.txt for how to run them.
#include "AlarmSound.h"
#include "AudioEngine.h"
#include "AudioFile.h"
#include "AudioService.h"
#include "Audio_PCM5101.h"
#include "Messages.h"
#include "Services.h"
#include "Settings.h"
#include "SettingsStore.h"
#include "TestSound.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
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

static constexpr float FULL = 2147483648.0f;
static constexpr int32_t LOUDEST = INT32_MAX;

// ---- What the service needs ----

static std::map<std::string, int32_t> s_stored;
static std::mutex s_store_mutex;

bool SettingsStore_Open() { return true; }
bool SettingsStore_Read(const char* key, int32_t* value) {
    std::lock_guard<std::mutex> lock(s_store_mutex);
    auto found = s_stored.find(key);
    if (found == s_stored.end()) {
        return false;
    }
    *value = found->second;
    return true;
}
bool SettingsStore_Read(const char*, std::string*) { return false; }
bool SettingsStore_Write(const char* key, int32_t value) {
    std::lock_guard<std::mutex> lock(s_store_mutex);
    s_stored[key] = value;
    return true;
}
bool SettingsStore_Write(const char*, const std::string&) { return true; }
bool SettingsStore_Erase() { return true; }
bool SettingsStore_EraseFlash() { return true; }

static bool s_speaker_works = true;
static bool s_tasks_start = true;
static bool s_files_work = true;
static std::mutex s_played_mutex;
static std::vector<int32_t> s_played;

bool Speaker_Init() { return s_speaker_works; }
bool Speaker_SetSampleRate(uint32_t) { return true; }
bool Speaker_Write(const int32_t* samples, size_t frames) {
    std::lock_guard<std::mutex> lock(s_played_mutex);
    s_played.insert(s_played.end(), samples, samples + frames * 2);
    return true;
}

bool Service_StartTask(const char*, void (*run)(), uint32_t, unsigned) {
    if (s_tasks_start) {
        std::thread(run).detach();
    }
    return s_tasks_start;
}

// ---- Pretend sources and output ----

// The same value all the time, which is the worst case: any jump in the result was made by the engine
class Constant : public AudioSource {
    public:
        Constant(int32_t left, int32_t right, uint32_t rate = 48000) : left(left), right(right), rate(rate) {}
        bool Start() override {
            starts++;
            running = true;
            return works;
        }
        void Stop() override { running = false; }
        uint32_t SampleRate() override { return rate; }
        size_t Read(int32_t* samples, size_t frames) override {
            frames = std::min(frames, left_to_play);
            for (size_t i = 0; i < frames; i++) {
                samples[i * 2] = left;
                samples[i * 2 + 1] = right;
            }
            left_to_play -= frames;
            return frames;
        }
        bool Finished() override { return ends && left_to_play == 0; }

        int32_t left, right;
        uint32_t rate;
        size_t left_to_play = SIZE_MAX;
        bool ends = true;
        bool works = true;
        bool running = false;
        int starts = 0;
};

class Recorder : public AudioOutput {
    public:
        explicit Recorder(bool mono) : mono(mono) {}
        bool IsMono() override { return mono; }
        bool SetSampleRate(uint32_t hz) override {
            CHECK(samples.empty() || (samples[samples.size() - 1] == 0 && samples[samples.size() - 2] == 0));
            rates.push_back(hz);
            return rate_works;
        }
        bool Write(const int32_t* new_samples, size_t frames) override {
            samples.insert(samples.end(), new_samples, new_samples + frames * 2);
            return works;
        }

        float Last(int side) const { return static_cast<float>(samples[samples.size() - 2 + side]) / FULL; }

        // The biggest change from one frame to the next, as a part of full scale
        float Biggest_Step() const {
            float biggest = 0;
            float before[2] = {};
            for (size_t i = 0; i < samples.size(); i++) {
                const float now = static_cast<float>(samples[i]) / FULL;
                biggest = std::max(biggest, std::fabs(now - before[i % 2]));
                before[i % 2] = now;
            }
            return biggest;
        }

        bool mono;
        bool works = true;
        bool rate_works = true;
        std::vector<int32_t> samples;
        std::vector<uint32_t> rates;
};

static void Run(AudioEngine& engine, int blocks) {
    for (int i = 0; i < blocks; i++) {
        engine.Process();
    }
}

// Runs until it is done. Returns the number of blocks
static int Run_To_End(AudioEngine& engine) {
    int blocks = 0;
    while (blocks < 10000 && engine.Process()) {
        blocks++;
    }
    CHECK(blocks < 10000);
    return blocks;
}

static bool Near(float a, float b) {
    return std::fabs(a - b) < 0.001f;
}

// ---- The engine ----

static void Test_Mono() {
    printf("Stereo is mixed to mono\n");
    Recorder speaker(true);
    AudioEngine engine(speaker);
    engine.SetGain(1);
    Constant right_only(0, LOUDEST);
    engine.Play(&right_only);
    Run(engine, 20);
    CHECK(Near(speaker.Last(0), 0.5f));  // The only side that is wired to the speaker
    CHECK(Near(speaker.Last(1), 0.5f));

    Constant both(LOUDEST, LOUDEST);  // Must not overflow
    engine.Play(&both);
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), 1.0f));
    Constant lowest(INT32_MIN, INT32_MIN);
    engine.Play(&lowest);
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), -1.0f));

    Recorder headphones(false);
    AudioEngine stereo(headphones);
    stereo.SetGain(1);
    stereo.Play(&right_only);
    Run(stereo, 20);
    CHECK(headphones.Last(0) == 0);
    CHECK(Near(headphones.Last(1), 1.0f));
}

static void Test_Gain() {
    printf("The volume rises evenly up to the limit\n");
    CHECK(Audio_Gain(0, false) == 0);
    CHECK(Audio_Gain(100, true) == 0);
    CHECK(Audio_Gain(1, false) > 0);
    for (int volume = 1; volume <= 100; volume++) {
        CHECK(Audio_Gain(volume, false) > Audio_Gain(volume - 1, false));
    }
    CHECK(Audio_Gain(1000, false) == Audio_Gain(100, false));

    // The sums in AudioEngine.cpp, for the loudest sound there is and a DAC that is 6% too loud
    const float volts = 2.1f * 1.06f * 2 * 11 / 15 * Audio_Gain(100, false);
    CHECK(2 * volts * volts / 8 < 0.55f * 2);
    CHECK(2 * volts * volts / 4 < 0.55f * 5);
}

static void Test_No_Clicks() {
    printf("No clicks\n");
    // A steady fade from silent to full in 30 ms has steps of 1/1440. A click is a step of 0.1 or more
    static constexpr float SMOOTH = 0.0055f;

    const auto check = [](const char* name, const std::function<void(AudioEngine&, Constant&)>& play) {
        Recorder speaker(true);
        AudioEngine engine(speaker);
        Constant source(LOUDEST, LOUDEST);
        engine.SetGain(1);
        engine.Play(&source);
        Run(engine, 20);
        CHECK(Near(speaker.Last(0), 1.0f));
        play(engine, source);
        const float step = speaker.Biggest_Step();
        printf("  %s: biggest step %.4f\n", name, step);
        CHECK(step < SMOOTH);
    };
    check("start", [](AudioEngine&, Constant&) {});
    check("stop", [](AudioEngine& engine, Constant& source) {
        engine.Play(nullptr);
        const int blocks = Run_To_End(engine);
        CHECK(blocks < 10);  // Within 75 ms
        CHECK(!source.running);
        CHECK(!engine.Process());
    });
    check("volume and mute", [](AudioEngine& engine, Constant&) {
        for (float gain : {0.1f, 0.9f, 0.0f, 1.0f, 0.0f}) {
            engine.SetGain(gain);
            Run(engine, 1);  // Also when it changes again before it got there
        }
        engine.SetGain(0);
        Run(engine, 60);
    });
    check("another source", [](AudioEngine& engine, Constant& source) {
        Constant other(INT32_MIN, INT32_MIN, 44100);
        engine.Play(&other);
        Run(engine, 40);
        CHECK(!source.running);
        CHECK(other.running);
        engine.Play(&source);
        engine.Play(&other);  // The newest wins, and it starts again
        Run(engine, 40);
        CHECK(other.starts == 2);
        engine.Play(nullptr);
        Run_To_End(engine);
    });
    check("the end of a song", [](AudioEngine& engine, Constant& source) {
        source.left_to_play = 1000;
        Run_To_End(engine);
        CHECK(!source.running);
    });
    check("a source that runs dry and goes on", [](AudioEngine& engine, Constant& source) {
        source.ends = false;
        source.left_to_play = 500;
        Run(engine, 20);
        CHECK(source.running);
        source.left_to_play = SIZE_MAX;
        Run(engine, 20);
        source.left_to_play = 100;
        Run(engine, 1);
        source.left_to_play = SIZE_MAX;
        Run(engine, 20);
        engine.Play(nullptr);
        Run_To_End(engine);
    });
    check("another sample rate", [](AudioEngine& engine, Constant& source) {
        source.rate = 8000;
        Run(engine, 40);
        engine.Play(nullptr);
        Run_To_End(engine);
    });
}

static void Test_Quiet_Clicks() {
    printf("No clicks at a low volume, compared with the sound itself\n");
    Recorder speaker(true);
    AudioEngine engine(speaker);
    Constant source(LOUDEST, LOUDEST);
    engine.SetGain(0.01f);
    engine.Play(&source);
    Run(engine, 20);
    engine.SetGain(0);
    Run(engine, 20);
    engine.SetGain(0.01f);
    Run(engine, 40);
    engine.Play(nullptr);
    Run_To_End(engine);
    CHECK(speaker.Biggest_Step() < 0.01f * 0.0055f);
}

static void Test_Failures() {
    printf("Failures\n");
    Recorder speaker(true);
    AudioEngine engine(speaker);
    engine.SetGain(1);
    CHECK(!engine.Process());  // Nothing to do yet

    Constant broken(1, 1);
    broken.works = false;
    engine.Play(&broken);
    CHECK(Run_To_End(engine) == 0);

    Constant source(LOUDEST, LOUDEST);
    speaker.rate_works = false;
    engine.Play(&source);
    Run_To_End(engine);
    CHECK(!source.running);

    speaker.rate_works = true;
    engine.Play(&source);
    Run(engine, 10);
    speaker.works = false;
    CHECK(!engine.Process());
    CHECK(!source.running);
}

static void Test_Test_Sound() {
    printf("The test sound\n");
    TestSound sound;
    Recorder speaker(true);
    AudioEngine engine(speaker);
    engine.SetGain(1);
    for (int i = 0; i < 2; i++) {  // Again after it ended
        speaker.samples.clear();
        engine.Play(&sound);
        Run_To_End(engine);
        const size_t frames = speaker.samples.size() / 2;
        CHECK(frames > 3 * 48000 && frames < 4 * 48000);
        const int32_t highest = *std::max_element(speaker.samples.begin(), speaker.samples.end());
        CHECK(static_cast<float>(highest) > 0.85f * FULL);
        // The steepest a sine wave of 1760 Hz gets is 2 pi x 1760 / 48000 = 0.23 of its height
        CHECK(speaker.Biggest_Step() < 0.22f);
        CHECK(speaker.Last(0) == 0);
    }
}

// ---- The service ----

static AudioSource* s_file = nullptr;
static std::string s_chosen;
bool AudioFile_Init() { return s_files_work; }
AudioSource& AudioFile_Source() { return *s_file; }
uint32_t AudioFile_Choose(const char* path, uint32_t, uint32_t) {
    s_chosen = path;
    return 1;
}

static std::string Shown() {
    Message message;
    if (!Messages_Next(&message)) {
        return "";
    }
    Messages_Closed(message.number, false);
    return message.title;
}

template <typename Condition>
static bool Wait_For(Condition condition) {
    for (int i = 0; i < 1000; i++) {
        if (condition()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

static size_t Played() {
    std::lock_guard<std::mutex> lock(s_played_mutex);
    return s_played.size() / 2;
}

static float Loudest_Played() {
    std::lock_guard<std::mutex> lock(s_played_mutex);
    int32_t loudest = 0;
    for (int32_t sample : s_played) {
        loudest = std::max(loudest, sample);
    }
    s_played.clear();
    return static_cast<float>(loudest) / FULL;
}

// A sound that must be heard, such as an alarm
class Insistent final : public Constant {
    public:
        Insistent() : Constant(LOUDEST, LOUDEST) {}
        int MinimumVolume() override { return 50; }
};

static void Test_Minimum_Volume() {
    printf("A source can play louder than the volume, also while muted\n");
    Recorder speaker(true);
    AudioEngine engine(speaker);
    engine.SetGain(Audio_Gain(100, true));
    Constant music(LOUDEST, LOUDEST);
    engine.Play(&music);
    Run(engine, 20);
    CHECK(speaker.Last(0) == 0);

    Insistent alarm;
    engine.Play(&alarm);
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), Audio_Gain(50, false)));
    engine.SetGain(Audio_Gain(20, false));  // Lower than it asks for
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), Audio_Gain(50, false)));
    engine.SetGain(Audio_Gain(100, false));  // A higher volume counts
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), Audio_Gain(100, false)));

    engine.SetGain(0);
    engine.Play(&music);  // Muted again, as before
    Run(engine, 40);
    CHECK(speaker.Last(0) == 0);
    CHECK(speaker.Biggest_Step() < 0.01f);
}

// The loudest sample of the next second and a bit, which holds a whole group of beeps and its pause. Counts silent frames
static float Loudest_Of(AlarmSound& sound, size_t* silent = nullptr) {
    float loudest = 0;
    std::vector<int32_t> block(AudioEngine::BLOCK_FRAMES * 2);
    for (int i = 0; i < 160; i++) {
        CHECK(sound.Read(block.data(), AudioEngine::BLOCK_FRAMES) == AudioEngine::BLOCK_FRAMES);
        for (size_t frame = 0; frame < AudioEngine::BLOCK_FRAMES; frame++) {
            loudest = std::max(loudest, std::fabs(static_cast<float>(block[frame * 2]) / FULL));
            if (silent != nullptr && block[frame * 2] == 0) {
                (*silent)++;
            }
        }
    }
    return loudest;
}

static void Test_Alarm_Sound() {
    printf("The alarm sound starts quietly and gets louder\n");
    AlarmSound sound;
    sound.Begin();
    CHECK(sound.Start());
    CHECK(sound.SampleRate() == 48000);
    CHECK(sound.MinimumVolume() > 0);
    size_t silent = 0;
    const float first = Loudest_Of(sound, &silent);
    CHECK(first > 0.05f && first < 0.15f);
    CHECK(silent > 160 * AudioEngine::BLOCK_FRAMES / 2);  // Beeps, not one tone
    float before = first;
    for (int i = 0; i < 30; i++) {  // Half a minute, and more
        const float now = Loudest_Of(sound);
        CHECK(now >= before - 0.001f);
        before = now;
    }
    CHECK(Near(before, 0.9f));
    CHECK(!sound.Finished());

    CHECK(sound.Start());  // After an interruption
    CHECK(Near(Loudest_Of(sound), 0.9f));
    sound.Begin();  // The next ringing
    CHECK(sound.Start());
    CHECK(Loudest_Of(sound) < 0.15f);
}

static void Test_Start_Failures() {
    printf("A failure to start is reported\n");
    s_speaker_works = false;
    CHECK(!Audio_Start());
    CHECK(Shown() == "No sound");
    s_speaker_works = true;
    s_tasks_start = false;
    CHECK(!Audio_Start());
    CHECK(Shown() == "No sound" || Shown().empty());  // Not repeated within 2 seconds
    s_tasks_start = true;
}

static void Test_Service() {
    printf("The service plays, follows the settings and stores them\n");
    CHECK(Settings_Start());
    CHECK(Audio_Start());
    CHECK(Shown().empty());
    CHECK(Played() == 0);

    SETTING_VOLUME.Set(100);
    Audio_PlayTestSound();
    CHECK(Wait_For([] { return Played() > 3 * 48000; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(Near(Loudest_Played(), 0.9f * Audio_Gain(100, false)));

    SETTING_VOLUME.Set(50);
    Audio_PlayTestSound();
    CHECK(Wait_For([] { return Played() > 3 * 48000; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(Near(Loudest_Played(), 0.9f * Audio_Gain(50, false)));

    SETTING_MUTED.Set(true);
    CHECK(SETTING_VOLUME.Get() == 50);
    Audio_PlayTestSound();
    CHECK(Wait_For([] { return Played() > 3 * 48000; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(Loudest_Played() == 0);

    CHECK(Settings_Save());
    std::lock_guard<std::mutex> lock(s_store_mutex);
    CHECK(s_stored["volume"] == 50);
    CHECK(s_stored["muted"] == 1);
}

// Never makes a sound, and counts how often it is started
class Silent final : public AudioSource {
    public:
        bool Start() override {
            starts++;
            running = true;
            return true;
        }
        void Stop() override { running = false; }
        uint32_t SampleRate() override { return 0; }
        size_t Read(int32_t*, size_t) override { return 0; }
        bool Finished() override { return false; }

        std::atomic<int> starts = 0;
        std::atomic<bool> running = false;
};

static void Test_Who_Has_The_Speaker() {
    printf("A source can tell whether it was asked for last, and only then play again or stop\n");
    static Silent radio;
    static Silent music;
    Audio_Play(radio);
    CHECK(Audio_IsCurrent(radio));
    CHECK(!Audio_IsCurrent(music));
    CHECK(Wait_For([] { return radio.starts == 1; }));
    CHECK(Audio_PlayAgain(radio));
    CHECK(Wait_For([] { return radio.starts == 2; }));

    Audio_Play(music);
    CHECK(!Audio_IsCurrent(radio));
    CHECK(Wait_For([] { return music.running && !radio.running; }));
    CHECK(!Audio_PlayAgain(radio));
    Audio_StopIf(radio);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(music.running);
    CHECK(radio.starts == 2);

    Audio_StopIf(music);
    CHECK(Wait_For([] { return !music.running; }));
    CHECK(!Audio_IsCurrent(music));
    CHECK(!Audio_PlayAgain(music));

    Audio_Play(radio);
    Audio_Stop();
    CHECK(!Audio_IsCurrent(radio));
}

int main() {
    g_started = true;
    Test_Mono();
    Test_Gain();
    Test_No_Clicks();
    Test_Quiet_Clicks();
    Test_Failures();
    Test_Test_Sound();
    Test_Minimum_Volume();
    Test_Alarm_Sound();
    Test_Start_Failures();
    Test_Service();
    Test_Who_Has_The_Speaker();
    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The service's tasks never end
}
