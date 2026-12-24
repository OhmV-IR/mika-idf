// Stands in for the ESP32-audioI2S library. Its files hold a rising count, and "decoding" happens in another thread
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

struct FakeFile {
    const char* path;
    uint32_t rate;
    size_t frames;
    int32_t first;  // The value of the first frame. The next one is 1 higher
};
extern const FakeFile FAKE_FILES[3];

class Audio {
    public:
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
                    std::lock_guard<std::mutex> lock(decoding);
                    file = &candidate;
                    position = 0;
                    running = true;
                    return true;
                }
            }
            return false;
        }
        void loop() {
            if (at_end) {
                at_end = false;
                stopSong();
            }
        }

    private:
        void Decode() {
            static constexpr size_t FRAMES = 1152;
            static int32_t samples[FRAMES * 2];
            while (true) {
                {
                    std::lock_guard<std::mutex> lock(decoding);
                    if (running && file != nullptr) {
                        size_t frames = 0;
                        while (frames < FRAMES && position < file->frames) {
                            samples[frames * 2] = samples[frames * 2 + 1] = file->first + static_cast<int32_t>(position);
                            frames++;
                            position++;
                        }
                        if (frames > 0) {
                            output(samples, frames, file->rate);
                        } else {
                            at_end = true;
                        }
                    }
                }
                std::this_thread::sleep_for(std::chrono::microseconds(100));
            }
        }

        pcm_output_t output = nullptr;
        std::mutex decoding;
        const FakeFile* file = nullptr;
        size_t position = 0;
        std::atomic<bool> running = false;
        std::atomic<bool> at_end = false;
};
