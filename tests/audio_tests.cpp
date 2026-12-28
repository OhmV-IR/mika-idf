// Tests for the sound: the mix to mono, the volume, the tone controls and the volume limit, changing source without clicks,
// and the service, with a pretend speaker. See CMakeLists.txt for how to run them.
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
#include <numbers>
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
static SpeakerPlace s_place = SPEAKER_AMPLIFIER;  // Use s_played_mutex
static int32_t s_loudest[2] = {};                 // By place, and the same
bool Speaker_SendTo(SpeakerPlace place) {
    std::lock_guard<std::mutex> lock(s_played_mutex);
    s_place = place;
    return true;
}
bool Speaker_Write(const int32_t* samples, size_t frames) {
    std::lock_guard<std::mutex> lock(s_played_mutex);
    s_loudest[s_place] = std::max(s_loudest[s_place], *std::max_element(samples, samples + frames * 2));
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

// ---- The tone and the volume limit ----

// Plays these samples, the same on both sides, and then nothing
class Wave final : public AudioSource {
    public:
        explicit Wave(std::vector<int32_t> wave, uint32_t rate = 48000) : wave(std::move(wave)), rate(rate) {}
        bool Start() override {
            position = 0;
            return true;
        }
        void Stop() override {}
        uint32_t SampleRate() override { return rate; }
        size_t Read(int32_t* samples, size_t frames) override {
            frames = std::min(frames, wave.size() - position);
            for (size_t i = 0; i < frames; i++) {
                samples[i * 2] = samples[i * 2 + 1] = wave[position++];
            }
            return frames;
        }
        bool Finished() override { return position == wave.size(); }

    private:
        std::vector<int32_t> wave;
        uint32_t rate;
        size_t position = 0;
};

// Full scale, or this part of it
static std::vector<int32_t> Sine(float hz, size_t frames, float height = 1, float rate = 48000) {
    std::vector<int32_t> wave(frames);
    for (size_t i = 0; i < frames; i++) {
        const float angle = 2 * std::numbers::pi_v<float> * std::fmod(hz * static_cast<float>(i) / rate, 1.0f);
        wave[i] = static_cast<int32_t>(height * 2147483520.0f * std::sin(angle));
    }
    return wave;
}

static std::vector<int32_t> Square(float hz, size_t frames, float rate = 48000) {
    std::vector<int32_t> wave = Sine(hz, frames, 1, rate);
    for (int32_t& sample : wave) {
        sample = sample >= 0 ? 2147483520 : -2147483520;
    }
    return wave;
}

// The highest sample, without its sign, as a part of full scale
static float Peak(const std::vector<int32_t>& samples, size_t from = 0) {
    float peak = 0;
    for (size_t i = from; i < samples.size(); i++) {
        peak = std::max(peak, std::fabs(static_cast<float>(samples[i]) / FULL));
    }
    return peak;
}

struct Tone {
    int bass, mid, treble;
};

// What comes out of the engine for this wave
static std::vector<int32_t> Played_With(const std::vector<int32_t>& wave, Tone tone, float gain, float ceiling,
                                        uint32_t rate = 48000) {
    Recorder speaker(true);
    AudioEngine engine(speaker);
    engine.SetGain(gain, ceiling);
    engine.SetTone(tone.bass, tone.mid, tone.treble);
    Wave source(wave, rate);
    engine.Play(&source);
    Run_To_End(engine);
    return speaker.samples;
}

// The impulse response of the tone, as AudioTone computes it
static std::vector<float> Response(AudioTone& tone) {
    tone.Reset();
    std::vector<float> response(1000);
    for (size_t i = 0; i < response.size(); i++) {
        response[i] = tone.Apply(i == 0 ? 1.0f : 0.0f, 0, 1);
    }
    return response;
}

// The wave of full scale that makes this tone go as high as it can, which it does with its last sample: each sample
// has the sign of what the response multiplies it by there
static std::vector<int32_t> Worst_Wave(const std::vector<float>& response) {
    std::vector<int32_t> wave(response.size());
    for (size_t i = 0; i < wave.size(); i++) {
        wave[i] = response[wave.size() - 1 - i] >= 0 ? 2147483520 : -2147483520;
    }
    return wave;
}

static void Test_Flat_Tone() {
    printf("A flat tone leaves every sample as it is\n");
    std::vector<int32_t> wave(20000);
    uint32_t noise = 1;
    for (int32_t& sample : wave) {
        noise = noise * 1664525 + 1013904223;
        sample = static_cast<int32_t>(noise);
    }
    const std::vector<int32_t> played = Played_With(wave, {0, 0, 0}, 0.5f, 1);
    bool exact = true;
    for (size_t i = 4000; i < wave.size(); i++) {  // After it faded in
        exact = exact && played[i * 2] == static_cast<int32_t>(static_cast<float>(wave[i]) * 0.5f);
    }
    CHECK(exact);
}

static void Test_Tone_Is_Heard() {
    printf("Each control changes its part of the sound\n");
    // Quietly, so that nothing is turned down
    const auto level = [](float hz, Tone tone) {
        return Peak(Played_With(Sine(hz, 12000), tone, 0.001f, 1), 12000);
    };
    const auto change = [&](float hz, Tone tone) { return 20 * std::log10(level(hz, tone) / level(hz, {0, 0, 0})); };
    CHECK(change(60, {6, 0, 0}) > 5 && change(1000, {6, 0, 0}) < 2 && change(12000, {6, 0, 0}) < 1);
    CHECK(change(60, {-6, 0, 0}) < -5 && change(12000, {-6, 0, 0}) > -1);
    CHECK(change(1000, {0, 6, 0}) > 4 && change(60, {0, 6, 0}) < 1 && change(12000, {0, 6, 0}) < 2);
    CHECK(change(1000, {0, -6, 0}) < -4 && change(60, {0, -6, 0}) > -1);
    CHECK(change(12000, {0, 0, 6}) > 4 && change(1000, {0, 0, 6}) < 1.5f && change(60, {0, 0, 6}) < 0.5f);
    CHECK(change(12000, {0, 0, -6}) < -4 && change(60, {0, 0, -6}) > -0.5f);
    CHECK(std::fabs(change(60, {6, 6, 6}) - 6) < 0.1f && std::fabs(change(1000, {6, 6, 6}) - 6) < 0.1f);
    // More than the controls go to is the most they go to
    CHECK(level(60, {99, -99, 99}) == level(60, {TONE_MOST_DB, -TONE_MOST_DB, TONE_MOST_DB}));
}

static void Test_Raise() {
    printf("Every tone: how far the engine turns it down is exactly how far the worst sound goes up\n");
    bool never_more = true, reached = true;
    for (uint32_t rate : {8000u, 48000u}) {
        AudioTone tone;
        tone.SetRate(rate);
        for (int bass = -TONE_MOST_DB; bass <= TONE_MOST_DB; bass++) {
            for (int mid = -TONE_MOST_DB; mid <= TONE_MOST_DB; mid++) {
                for (int treble = -TONE_MOST_DB; treble <= TONE_MOST_DB; treble++) {
                    tone.Set(bass, mid, treble);
                    const std::vector<int32_t> wave = Worst_Wave(Response(tone));
                    tone.Reset();
                    float highest = 0;
                    for (int32_t sample : wave) {
                        highest = std::max(highest, std::fabs(tone.Apply(static_cast<float>(sample) / FULL, 0, 1)));
                    }
                    never_more = never_more && highest <= tone.Raise(1) * 1.0005f;
                    // Raise is at least 1, also for a tone that only lowers
                    reached = reached && (tone.Raise(1) <= 1.001f || highest >= tone.Raise(1) * 0.999f);
                }
            }
        }
    }
    CHECK(never_more);
    CHECK(reached);
}

// True if the loud one is the quiet one twice over, so nothing was cut off: a clipped wave is not. One can end a block
// later than the other, while what is left of its last sample dies away
static bool Twice(const std::vector<int32_t>& loud, const std::vector<int32_t>& quiet) {
    for (size_t i = 0; i < std::max(loud.size(), quiet.size()); i++) {
        const float full = i < loud.size() ? static_cast<float>(loud[i]) : 0;
        const float half = i < quiet.size() ? static_cast<float>(quiet[i]) : 0;
        if (std::fabs(full - 2 * half) > 0.00001f * FULL) {
            return false;
        }
    }
    return true;
}

static std::vector<int32_t> Half(std::vector<int32_t> wave) {
    for (int32_t& sample : wave) {
        sample /= 2;
    }
    return wave;
}

static void Test_Never_Distorts() {
    printf("At full volume, no tone clips or goes beyond the speaker's limit\n");
    const float limit = Audio_Gain(100, false);
    bool under = true, clean = true, loud = true;
    for (int bass : {-TONE_MOST_DB, 0, TONE_MOST_DB}) {
        for (int mid : {-TONE_MOST_DB, 0, TONE_MOST_DB}) {
            for (int treble : {-TONE_MOST_DB, 0, TONE_MOST_DB}) {
                const Tone tone = {bass, mid, treble};
                AudioTone alone;
                alone.SetRate(48000);
                alone.Set(bass, mid, treble);
                std::vector<int32_t> worst(2400);  // Long enough to fade in first
                const std::vector<int32_t> end = Worst_Wave(Response(alone));
                worst.insert(worst.end(), end.begin(), end.end());
                for (const std::vector<int32_t>& wave : {worst, Square(50, 6000), Square(300, 6000),
                                                        Square(3000, 6000), Sine(60, 6000), Sine(10000, 6000)}) {
                    const std::vector<int32_t> played = Played_With(wave, tone, limit, limit);
                    under = under && Peak(played) <= limit * 1.00001f;
                    clean = clean && Twice(played, Played_With(Half(wave), tone, limit, limit));
                }
                // Not turned down more than needed: the worst wave still reaches the limit, unless the tone only lowers
                const bool only_lowers = bass < 0 && mid == bass && treble == bass;
                loud = loud && (only_lowers || Peak(Played_With(worst, tone, limit, limit)) > limit * 0.99f);
            }
        }
    }
    CHECK(under);
    CHECK(clean);
    CHECK(loud);
    // Raised bass is louder bass where there is room for it, and every step of the volume is heard
    float before = 0, flat_before = 0;
    bool louder = true, rising = true;
    for (int volume = 1; volume <= 100; volume++) {
        const float gain = Audio_Gain(volume, false);
        const float raised = Peak(Played_With(Sine(60, 6000), {TONE_MOST_DB, 0, 0}, gain, limit));
        const float flat = Peak(Played_With(Sine(60, 6000), {0, 0, 0}, gain, limit));
        louder = louder && (volume > 70 || raised > flat * 1.3f);
        rising = rising && raised > before && flat > flat_before;
        before = raised;
        flat_before = flat;
    }
    CHECK(louder);
    CHECK(rising);
}

static void Test_Volume_Limit() {
    printf("The volume stops at the limit, also with the tone raised\n");
    const float full = Audio_Gain(100, false);
    const float half = Audio_Gain(50, false);
    const std::vector<int32_t> square = Square(100, 6000);
    CHECK(Near(Peak(Played_With(square, {0, 0, 0}, full, half)), half));
    CHECK(Near(Peak(Played_With(square, {0, 0, 0}, Audio_Gain(30, false), half)), Audio_Gain(30, false)));
    for (Tone tone : {Tone{6, 6, 6}, Tone{6, 0, 0}, Tone{6, -6, 6}}) {
        CHECK(Peak(Played_With(square, tone, full, half)) <= half * 1.00001f);
    }
}

// Moves every control from end to end while a sound plays, as fingers on the sliders would
static std::vector<int32_t> Dragged(const std::vector<int32_t>& wave, float limit) {
    Recorder speaker(true);
    AudioEngine engine(speaker);
    Wave source(wave);
    engine.SetGain(limit, limit);
    engine.Play(&source);
    int step = 0;
    do {
        const int tone = (step % 25) - 12;
        const int clamped = std::clamp(tone, -TONE_MOST_DB, TONE_MOST_DB);
        engine.SetTone(clamped, -clamped, (step / 3) % 2 != 0 ? TONE_MOST_DB : -TONE_MOST_DB);
        const float ceiling = (step / 40) % 2 != 0 ? limit / 4 : limit;
        engine.SetGain(limit, ceiling);
        step++;
    } while (engine.Process());
    return speaker.samples;
}

static void Test_Dragging() {
    printf("Dragging the sliders while playing does not click or clip\n");
    const float limit = Audio_Gain(100, false);
    for (const std::vector<int32_t>& wave : {Square(70, 96000), Square(1000, 96000), Sine(200, 96000)}) {
        const std::vector<int32_t> played = Dragged(wave, limit);
        CHECK(Peak(played) <= limit * 1.00001f);
        CHECK(Twice(played, Dragged(Half(wave), limit)));
    }
    // The same value all the time, so any jump is made by the engine
    Recorder speaker(true);
    speaker.samples = Dragged(std::vector<int32_t>(96000, 2147483520), limit);
    CHECK(speaker.Biggest_Step() < 0.0055f);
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
    engine.SetGain(Audio_Gain(20, false), Audio_Gain(30, false));  // The volume limit goes before what it asks for
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), Audio_Gain(30, false)));

    engine.SetGain(0);
    engine.Play(&music);  // Muted again, as before
    Run(engine, 40);
    CHECK(speaker.Last(0) == 0);
    CHECK(speaker.Biggest_Step() < 0.01f);
}

// A song that the sleep timer fades out
class Fading final : public Constant {
    public:
        Fading() : Constant(LOUDEST, LOUDEST) {}
        float Fade() override { return part; }
        float part = 1;
};

static void Test_Fade() {
    printf("A source that fades out leaves the volume alone, and an alarm after it is as loud as ever\n");
    Recorder speaker(true);
    AudioEngine engine(speaker);
    engine.SetGain(Audio_Gain(80, false));
    Fading music;
    engine.Play(&music);
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), Audio_Gain(80, false)));
    music.part = 0.25f;
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), Audio_Gain(80, false) / 4));
    engine.SetGain(Audio_Gain(40, false));  // The volume still counts
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), Audio_Gain(40, false) / 4));
    engine.SetGain(Audio_Gain(80, false));
    music.part = 0;
    Run(engine, 80);
    CHECK(speaker.Last(0) == 0);

    Insistent alarm;
    engine.Play(&alarm);  // The music fades out for good first, and is not heard again in that time
    Run(engine, 4);
    CHECK(speaker.Last(0) < Audio_Gain(80, false) / 50);
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), Audio_Gain(80, false)));
    music.part = 1;
    engine.Play(&music);
    Run(engine, 40);
    CHECK(Near(speaker.Last(0), Audio_Gain(80, false)));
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

static void Test_Headphones() {
    printf("The sound moves between the speaker and headphones, without clicks\n");
    Recorder speaker(true);
    Recorder headphones(false);
    AudioEngine engine(speaker);
    engine.SetGain(0.1f, 0.1f);
    Constant song(LOUDEST, 0);
    engine.Play(&song);
    Run(engine, 20);
    CHECK(Near(speaker.Last(0), 0.05f));  // The mix of both sides
    CHECK(!engine.PlaysOnHeadphones());

    engine.SetHeadphones(&headphones, 1, 1);
    Run(engine, 20);
    CHECK(engine.PlaysOnHeadphones());
    CHECK(speaker.Last(0) == 0 && speaker.Last(1) == 0);  // It faded out there
    CHECK(Near(headphones.Last(0), 1.0f) && headphones.Last(1) == 0);
    CHECK(headphones.rates == std::vector<uint32_t>{48000});
    CHECK(song.starts == 1);  // It went on
    CHECK(speaker.Biggest_Step() < 0.0055f && headphones.Biggest_Step() < 0.0055f);

    printf("A song that is paused does not count as playing on them\n");
    class Pausing : public Constant {
        public:
            Pausing() : Constant(LOUDEST, 0) {}
            size_t Read(int32_t* samples, size_t frames) override { return paused ? 0 : Constant::Read(samples, frames); }
            bool paused = false;
    } pausing;
    engine.Play(&pausing);
    Run(engine, 20);
    CHECK(engine.PlaysOnHeadphones());
    pausing.paused = true;
    Run(engine, 20);
    CHECK(!engine.PlaysOnHeadphones());
    pausing.paused = false;
    Run(engine, 20);
    CHECK(engine.PlaysOnHeadphones());
    engine.Play(&song);
    Run(engine, 20);

    printf("An alarm only from the speaker, never as loud as the headphones were\n");
    class Ring : public Constant {
        public:
            Ring() : Constant(LOUDEST, LOUDEST) {}
            bool OnlyOnSpeaker() override { return true; }
    } ring;
    const size_t heard = headphones.samples.size();
    engine.Play(&ring);
    Run(engine, 20);
    CHECK(!engine.PlaysOnHeadphones());
    CHECK(Near(speaker.Last(0), 0.1f));
    CHECK(*std::max_element(speaker.samples.begin(), speaker.samples.end()) < 0.1001f * FULL);
    CHECK(headphones.samples.size() < heard + 10 * AudioEngine::BLOCK_FRAMES * 2 && headphones.Last(0) == 0);

    engine.Play(&song);
    Run(engine, 20);
    CHECK(engine.PlaysOnHeadphones() && Near(headphones.Last(0), 1.0f));
    CHECK(speaker.Last(0) == 0);

    printf("Back to the speaker, at the speaker's volume\n");
    const size_t before = speaker.samples.size();
    engine.SetHeadphones(nullptr, 0, 0);
    Run(engine, 20);
    CHECK(!engine.PlaysOnHeadphones() && headphones.Last(0) == 0);
    CHECK(Near(speaker.Last(0), 0.05f));
    CHECK(*std::max_element(speaker.samples.begin() + static_cast<std::ptrdiff_t>(before), speaker.samples.end()) <
          0.0501f * FULL);
    CHECK(speaker.Biggest_Step() < 0.0055f && headphones.Biggest_Step() < 0.0055f);

    printf("Quickly back and forth\n");
    for (int i = 0; i < 40; i++) {
        engine.SetHeadphones(i % 2 == 0 ? &headphones : nullptr, 1, 1);
        Run(engine, i % 7);
    }
    CHECK(speaker.Biggest_Step() < 0.0055f && headphones.Biggest_Step() < 0.0055f);
    CHECK(song.starts == 3);

    CHECK(Audio_HeadphonesGain(100, false) == 1 && Audio_HeadphonesGain(100, true) == 0);
    CHECK(Audio_Gain(50, false) < Audio_HeadphonesGain(50, false));
}

// After Test_Service, which started it
static void Test_Service_Headphones() {
    printf("The service with headphones\n");
    const auto loudest = [](SpeakerPlace place) {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));  // What played before has faded out
        {
            std::lock_guard<std::mutex> lock(s_played_mutex);
            s_loudest[place] = 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        std::lock_guard<std::mutex> lock(s_played_mutex);
        return static_cast<float>(s_loudest[place]) / FULL;
    };
    static Constant song(LOUDEST, LOUDEST);
    SETTING_MUTED.Set(false);
    SETTING_VOLUME_LIMIT.Set(100);
    SETTING_VOLUME.Set(50);
    SETTING_HEADPHONES_VOLUME.Set(80);
    for (IntSetting* tone : {&SETTING_BASS, &SETTING_MID, &SETTING_TREBLE}) {
        tone->Set(0);
    }
    CHECK(&Audio_VolumeSetting() == &SETTING_VOLUME && !Audio_HasHeadphones());
    Audio_Play(song);
    CHECK(Near(loudest(SPEAKER_AMPLIFIER), Audio_Gain(50, false)));
    CHECK(!Audio_PlaysOnHeadphones());

    Audio_SetHeadphones(AUDIO_HEADPHONES);
    CHECK(Near(loudest(SPEAKER_HEADER), Audio_HeadphonesGain(80, false)));
    CHECK(&Audio_VolumeSetting() == &SETTING_HEADPHONES_VOLUME && Audio_PlaysOnHeadphones());
    SETTING_VOLUME_LIMIT.Set(60);  // For headphones too
    CHECK(Audio_HeadphonesVolume() == 60);
    CHECK(Near(loudest(SPEAKER_HEADER), Audio_HeadphonesGain(60, false)));
    Audio_SetHeadphones(AUDIO_HEADPHONES_WITH_VOLUME);
    CHECK(Near(loudest(SPEAKER_HEADER), 1));
    SETTING_MUTED.Set(true);
    CHECK(loudest(SPEAKER_HEADER) == 0);
    SETTING_MUTED.Set(false);

    static AlarmSound alarm;
    Audio_Play(alarm);
    CHECK(loudest(SPEAKER_AMPLIFIER) > 0);
    CHECK(!Audio_PlaysOnHeadphones() && Audio_HasHeadphones());
    Audio_Stop();
    Audio_SetHeadphones(AUDIO_NO_HEADPHONES);
    CHECK(&Audio_VolumeSetting() == &SETTING_VOLUME);
    SETTING_VOLUME_LIMIT.Set(100);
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
    // What could be in flash after damage: nothing here is in its range
    s_stored = {{"volume", 5000}, {"vol_limit", 1000}, {"bass", 99}, {"mid", -99}, {"treble", INT32_MAX}};
    CHECK(Settings_Start());
    CHECK(SETTING_VOLUME.Get() == 50 && SETTING_VOLUME_LIMIT.Get() == 100);
    CHECK(SETTING_BASS.Get() == 0 && SETTING_MID.Get() == 0 && SETTING_TREBLE.Get() == 0);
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

    // The volume limit stops the volume, which is kept for when the limit is raised again
    SETTING_MUTED.Set(false);
    SETTING_VOLUME.Set(100);
    SETTING_VOLUME_LIMIT.Set(40);
    Audio_PlayTestSound();
    CHECK(Wait_For([] { return Played() > 3 * 48000; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(Near(Loudest_Played(), 0.9f * Audio_Gain(40, false)));
    CHECK(SETTING_VOLUME.Get() == 100);

    // And the tone reaches the speaker: the lowest note goes down with the bass, and nothing goes above the limit
    SETTING_BASS.Set(TONE_MOST_DB);
    SETTING_MID.Set(-2);
    SETTING_TREBLE.Set(3);
    Audio_PlayTestSound();
    CHECK(Wait_For([] { return Played() > 3 * 48000; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const float toned = Loudest_Played();
    CHECK(toned > 0 && toned <= Audio_Gain(40, false) && !Near(toned, 0.9f * Audio_Gain(40, false)));

    CHECK(Settings_Save());
    std::lock_guard<std::mutex> lock(s_store_mutex);
    CHECK(s_stored["volume"] == 100);
    CHECK(s_stored["muted"] == 0);
    CHECK(s_stored["vol_limit"] == 40);
    CHECK(s_stored["bass"] == 6 && s_stored["mid"] == -2 && s_stored["treble"] == 3);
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
    Test_Flat_Tone();
    Test_Tone_Is_Heard();
    Test_Raise();
    Test_Never_Distorts();
    Test_Volume_Limit();
    Test_Dragging();
    Test_Minimum_Volume();
    Test_Fade();
    Test_Alarm_Sound();
    Test_Headphones();
    Test_Start_Failures();
    Test_Service();
    Test_Who_Has_The_Speaker();
    Test_Service_Headphones();
    printf(s_failures == 0 ? "All passed\n" : "%d checks FAILED\n", s_failures);
    fflush(stdout);
    std::_Exit(s_failures == 0 ? 0 : 1);  // The service's tasks never end
}
