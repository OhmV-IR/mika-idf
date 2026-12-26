// Stands in for the ESP32-audioI2S library. Its files hold a rising count, and "decoding" happens in another thread
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

struct FakeFile {
    const char* path;
    uint32_t rate;
    size_t frames;
    int32_t first;  // The value of the first frame. The next one is 1 higher
    size_t rate_changes_at = SIZE_MAX;  // To LATER_RATE
    size_t missing = 0;                 // The file says that it has this many frames more
    size_t slow_from = SIZE_MAX;        // Reading what comes after this takes longer than usual
    static constexpr uint32_t LATER_RATE = 22050;
};
extern const FakeFile FAKE_FILES[7];
static constexpr uint32_t FAKE_SECONDS = 100;  // What each file says its length is

// The addresses that the pretend network knows. Those of streams play the file of the same number in FAKE_FILES
struct FakeStream {
    const char* url;
    int file;  // -1 if the connection fails
    const char* name;
    const char* title;
};
extern const FakeStream FAKE_STREAMS[4];
extern std::atomic<int> g_connects;

class Audio {
    public:
        typedef enum { evt_name, evt_streamtitle, evt_log } event_t;
        struct msg_t {
            const char* msg = nullptr;
            const char* s = nullptr;
            event_t e = evt_log;
        };
        inline static std::function<void(msg_t)> audio_info_callback;

        void setConnectionTimeout(uint16_t, uint16_t) {}
        bool connecttohost(const char* url) {
            stopSong();
            g_connects++;
            for (const FakeStream& stream : FAKE_STREAMS) {
                if (std::string(url) == stream.url && stream.file >= 0) {
                    audio_info_callback({stream.name, nullptr, evt_name});
                    audio_info_callback({stream.title, nullptr, evt_streamtitle});
                    Open(FAKE_FILES[stream.file]);
                    return true;
                }
            }
            audio_info_callback({"", nullptr, evt_name});  // As the library does after a failure
            return false;
        }

        typedef void (*pcm_output_t)(const int32_t* samples, size_t frames, uint32_t sampleRate);
        bool beginWithoutI2S(pcm_output_t new_output) {
            output = new_output;
            std::thread([this] { Decode(); }).detach();
            return true;
        }
        uint8_t getVolumeSteps() { return 21; }
        void setVolume(uint8_t) {}
        bool isRunning() { return running; }

        uint32_t stopSong() {
            running = false;
            std::lock_guard<std::mutex> lock(decoding);  // Waits for the output function, as the library does
            file = nullptr;
            return 0;
        }
        template <typename Files>
        bool connecttoFS(Files&, const char* path) {
            stopSong();
            for (const FakeFile& candidate : FAKE_FILES) {
                if (std::string(path) == candidate.path) {
                    Open(candidate);
                    return true;
                }
            }
            return false;
        }
        bool inputEnded() { return file != nullptr && loaded >= file->frames; }
        uint32_t getAudioFileDuration() { return running && file != nullptr ? FAKE_SECONDS : 0; }
        // As the library, it cannot jump before it has read something. Each file has FAKE_SECONDS
        int seekToPart(float part) {
            std::lock_guard<std::mutex> lock(decoding);
            if (file == nullptr || loaded == 0) {
                return 0;
            }
            if (std::string(file->path) == "/short.wav") {
                return -1;
            }
            jump_to = static_cast<size_t>(part * static_cast<float>(file->frames));
            return 1;
        }
        uint32_t inBufferFilled() { return static_cast<uint32_t>(loaded - position); }
        void loop() {
            if (jump_to != SIZE_MAX) {  // Only then does it wait for the decoder, as the library does
                std::lock_guard<std::mutex> lock(decoding);
                position = jump_to;
                loaded = jump_to;
                jump_to = SIZE_MAX;
                at_end = false;
                return;
            }
            if (running && loaded < file->frames) {
                if (loaded >= file->slow_from) {
                    static constexpr std::chrono::milliseconds SLOW(3000);
                    const auto now = std::chrono::steady_clock::now();
                    if (loaded + 5000 >= file->frames) {
                        std::this_thread::sleep_for(SLOW);  // The last read, which waits as a real card does
                    } else if (slow_at != loaded) {
                        slow_at = loaded;
                        slow_since = now;
                        return;
                    } else if (now - slow_since < SLOW) {
                        return;  // Even without waiting, it must not count as the end
                    }
                }
                loaded = std::min(loaded + 5000, file->frames);
            }
            if (at_end) {
                at_end = false;
                stopSong();
            }
        }

    private:
        void Open(const FakeFile& opened) {
            std::lock_guard<std::mutex> lock(decoding);
            file = &opened;
            position = 0;
            loaded = 0;
            jump_to = SIZE_MAX;
            at_end = false;  // The decoder may have set it again while loop() stopped the file before
            running = true;
        }

        void Decode() {
            static constexpr size_t FRAMES = 1152;
            static int32_t samples[FRAMES * 2];
            while (true) {
                {
                    std::lock_guard<std::mutex> lock(decoding);
                    if (running && file != nullptr) {
                        size_t frames = 0;
                        while (frames < FRAMES && position < loaded &&
                               !(frames > 0 && position == file->rate_changes_at)) {
                            samples[frames * 2] = samples[frames * 2 + 1] = file->first + static_cast<int32_t>(position);
                            frames++;
                            position++;
                        }
                        if (frames > 0) {
                            output(samples, frames, position > file->rate_changes_at ? FakeFile::LATER_RATE : file->rate);
                        } else if (position == file->frames + file->missing) {
                            at_end = true;
                        }  // Otherwise the library waits for more, however long that takes
                    }
                }
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        }

        pcm_output_t output = nullptr;
        std::mutex decoding;
        const FakeFile* file = nullptr;
        std::atomic<size_t> position = 0;
        std::atomic<size_t> loaded = 0;
        size_t jump_to = SIZE_MAX;
        size_t slow_at = SIZE_MAX;
        std::chrono::steady_clock::time_point slow_since;
        std::atomic<bool> running = false;
        std::atomic<bool> at_end = false;
};
