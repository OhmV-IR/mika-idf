#include "BenchDevices.h"

#include "sdkconfig.h"

#if CONFIG_BENCH
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_heap_caps.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "Bench.h"
#include "ClockService.h"
#include "RTC_PCF85063.h"
#include "SD_Card.h"
#include "SettingsStore.h"
#include "Storage.h"
#include "WifiService.h"

// Other branches may not have the audio service yet
#if __has_include("AudioService.h")
#include "AudioService.h"
#include "TestSound.h"
#define HAS_AUDIO 1
#endif

static void Wait(uint32_t ms) {
    const TickType_t start = xTaskGetTickCount();
    while (xTaskGetTickCount() - start < pdMS_TO_TICKS(ms)) {
        vTaskDelay(std::min<TickType_t>(pdMS_TO_TICKS(ms) - (xTaskGetTickCount() - start), pdMS_TO_TICKS(10)));
        Bench_SendEvents();
    }
}

// ---- The BOOT button ----

static constexpr gpio_num_t BUTTON_PIN = GPIO_NUM_0;  // Low while the button is down
static constexpr int32_t LONGEST_PRESS_MS = 10000;

// Pulls the pin low from inside the chip, so the firmware reads the pin as with a real press. As an open drain it never
// drives the pin high, so pressing the real button at the same time does no harm.
BenchAnswer Bench_Press(const BenchWords& words) {
    std::vector<int32_t> times;
    for (size_t i = 1; i < words.size(); i++) {
        int32_t ms = 0;
        if (!Bench_Number(words[i], &ms) || ms < 1 || ms > LONGEST_PRESS_MS) {
            return {false, "needs times of 1 to 10000 ms"};
        }
        times.push_back(ms);
    }
    if (times.size() % 2 == 0) {
        return {false, "must start and end with the button down"};
    }
    gpio_set_level(BUTTON_PIN, 1);
    bool worked = gpio_set_direction(BUTTON_PIN, GPIO_MODE_INPUT_OUTPUT_OD) == ESP_OK;
    bool down = true;
    for (const int32_t ms : times) {
        gpio_set_level(BUTTON_PIN, down ? 0 : 1);
        down = !down;
        esp_rom_delay_us(20);
        worked = worked && gpio_get_level(BUTTON_PIN) == (down ? 1 : 0);
        Wait((uint32_t)ms);
    }
    gpio_set_level(BUTTON_PIN, 1);
    // Holding it down during a restart would start the chip's download mode instead of the firmware
    gpio_set_direction(BUTTON_PIN, GPIO_MODE_INPUT);
    return {worked, worked ? "" : "the pin did not follow. Is the button held down?"};
}

// ---- Sound ----

#if HAS_AUDIO
namespace {
// The test sound with a gap of 2 ms in it, ten times a second. Each gap starts and ends with a click
class BrokenSound final : public AudioSource {
    public:
        bool Start() override {
            position = 0;
            return sound.Start();
        }
        void Stop() override { sound.Stop(); }
        uint32_t SampleRate() override { return sound.SampleRate(); }
        bool Finished() override { return sound.Finished(); }
        size_t Read(int32_t* samples, size_t frames) override {
            const size_t count = sound.Read(samples, frames);
            for (size_t i = 0; i < count; i++, position++) {
                if (position % (TestSound::RATE / 10) < TestSound::RATE / 500) {
                    samples[i * 2] = samples[i * 2 + 1] = 0;
                }
            }
            return count;
        }

    private:
        TestSound sound;
        uint32_t position = 0;
};
}  // namespace

BenchAnswer Bench_Play(const BenchWords& words) {
    static BrokenSound broken;
    if (words.size() == 3 && words[1] == "file") {
        Audio_PlayFile(words[2].c_str());
    } else if (words.size() == 2 && words[1] == "test") {
        Audio_PlayTestSound();
    } else if (words.size() == 2 && words[1] == "broken") {
        Audio_Play(broken);
    } else if (words.size() == 2 && words[1] == "nothing") {
        Audio_Stop();
    } else {
        return {false, "play test, play broken, play nothing, or play file <path>"};
    }
    return {true, ""};
}
#else
BenchAnswer Bench_Play(const BenchWords&) {
    return {false, "this firmware has no AudioService yet"};
}
#endif

// ---- Listening ----

static constexpr uint32_t LISTEN_RATE = 48000;  // Of the microphone. On the wire it is that of what plays
static constexpr int32_t LONGEST_MS = 20000;
static constexpr size_t SAMPLES_AT_ONCE = 600;

static int16_t* s_heard = nullptr;  // In PSRAM
static size_t s_heard_room = 0;     // In samples
static std::atomic<size_t> s_heard_count = 0;
static std::atomic<bool> s_listening = false;

// The microphone sits next to the speaker, so it hears the speaker wherever the board is. The wire is the one from the chip
// to the DAC, which this reads without disturbing it. See docs/hardware.md for the pins
static i2s_chan_handle_t Open_Listener(bool wire) {
    i2s_chan_handle_t channel = nullptr;
    // The speaker has the other I2S controller, and gives the clock on its wire
    i2s_chan_config_t config = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, wire ? I2S_ROLE_SLAVE : I2S_ROLE_MASTER);
    if (i2s_new_channel(&config, nullptr, &channel) != ESP_OK) {
        return nullptr;
    }
    i2s_std_config_t format = {};
    format.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(LISTEN_RATE);
    format.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO);
    format.slot_cfg.slot_mask = wire ? I2S_STD_SLOT_LEFT : I2S_STD_SLOT_RIGHT;  // Only the left one reaches the speaker
    format.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    format.gpio_cfg.bclk = wire ? GPIO_NUM_48 : GPIO_NUM_15;
    format.gpio_cfg.ws = wire ? GPIO_NUM_38 : GPIO_NUM_2;
    format.gpio_cfg.dout = I2S_GPIO_UNUSED;
    format.gpio_cfg.din = wire ? GPIO_NUM_47 : GPIO_NUM_39;
    if (i2s_channel_init_std_mode(channel, &format) != ESP_OK || i2s_channel_enable(channel) != ESP_OK) {
        i2s_del_channel(channel);
        return nullptr;
    }
    return channel;
}

static void Record(void* channel) {
    const auto listener = static_cast<i2s_chan_handle_t>(channel);
    int32_t block[240];
    size_t bytes = 0;
    while (s_heard_count < s_heard_room && i2s_channel_read(listener, block, sizeof(block), &bytes, 1000) == ESP_OK) {
        size_t count = s_heard_count;
        for (size_t i = 0; i < bytes / sizeof(block[0]) && count < s_heard_room; i++) {
            s_heard[count++] = (int16_t)(block[i] >> 16);
        }
        s_heard_count = count;
    }
    i2s_channel_disable(listener);
    i2s_del_channel(listener);
    s_listening = false;
    vTaskDelete(nullptr);
}

BenchAnswer Bench_Listen(const BenchWords& words) {
    int32_t ms = 0;
    const bool wire = words[2] == "wire";
    if (!Bench_Number(words[1], &ms) || ms < 1 || ms > LONGEST_MS || (!wire && words[2] != "microphone")) {
        return {false, "listen <1 to 20000 ms> microphone, or listen <ms> wire"};
    }
    if (s_listening) {
        return {false, "it is still listening"};
    }
    heap_caps_free(s_heard);
    s_heard_count = 0;
    s_heard_room = LISTEN_RATE / 1000 * (size_t)ms;
    s_heard = static_cast<int16_t*>(heap_caps_malloc(s_heard_room * sizeof(int16_t), MALLOC_CAP_SPIRAM));
    if (s_heard == nullptr) {
        s_heard_room = 0;
        return {false, "too little memory"};
    }
    i2s_chan_handle_t listener = Open_Listener(wire);
    if (listener == nullptr) {
        return {false, "I2S did not start"};
    }
    s_listening = true;
    if (xTaskCreate(Record, "Listen", 4096, listener, 9, nullptr) != pdPASS) {
        i2s_channel_disable(listener);
        i2s_del_channel(listener);
        s_listening = false;
        return {false, "too little memory"};
    }
    return {true, ""};
}

BenchAnswer Bench_Heard(const BenchWords& words) {
    const size_t count = s_heard_count;
    if (words.size() == 1) {
        return {true, Bench_Format("samples=%u rate=%u listening=%d", (unsigned)count, (unsigned)LISTEN_RATE, s_listening ? 1 : 0)};
    }
    int32_t first = 0;
    if (!Bench_Number(words[1], &first) || first < 0 || (size_t)first >= count) {
        return {false, "there is no such sample"};
    }
    return {true, Bench_ToHex(&s_heard[first], std::min(SAMPLES_AT_ONCE, count - (size_t)first) * sizeof(int16_t))};
}

// ---- Wi-Fi ----

// Only answers about networks that the PC names, so that no other name gets into a log
BenchAnswer Bench_Wifi(const BenchWords& words) {
    const std::string& what = words[1];
    const std::string name = words.size() > 2 ? words[2] : "";
    if (what == "scan" && words.size() == 2) {
        Wifi_Scan();
        return {true, ""};
    }
    if (what == "saved" && words.size() == 2) {
        const std::vector<WifiListItem> networks = Wifi_Networks();
        return {true, std::to_string(std::ranges::count_if(networks, &WifiListItem::saved))};
    }
    if (what == "join" && words.size() == 4) {
        Wifi_Join(name, words[3]);
        return {true, ""};
    }
    if (words.size() != 3) {
        return {false, "wifi scan, saved, join <name> <password>, rejoin <name>, forget <name> or find <name>"};
    }
    if (what == "rejoin") {
        const bool known = Wifi_JoinSaved(name);
        return {known, known ? "" : "this network is not saved"};
    }
    if (what == "forget") {
        Wifi_Forget(name);
        return {true, ""};
    }
    if (what == "find") {
        for (const WifiListItem& network : Wifi_Networks()) {
            if (network.name == name) {
                return {true, Bench_Format("found=1 level=%d security=%d saved=%d connected=%d in_range=%d", network.level,
                                           network.security, network.saved, network.connected, network.in_range)};
            }
        }
        return {true, "found=0 level=0 security=0 saved=0 connected=0 in_range=0"};
    }
    return {false, "no such Wi-Fi command"};
}

// ---- The SD card ----

#define CARD "/sdcard"
#define OUR_FOLDER CARD "/bench"

static bool Card_Ready(BenchAnswer* answer) {
    static const char* const WHY[] = {"", "there is no SD card in the board", "the SD card cannot be read", "the SD driver failed"};
    const SD_Result result = SD_IsAvailable() ? SD_READY : SD_Init();
    *answer = {result == SD_READY, WHY[result]};
    return answer->ok;
}

// Writes only in /bench, never to the user's own files
BenchAnswer Bench_File(const BenchWords& words) {
    BenchAnswer answer;
    if (!Bench_FileName(words[2])) {
        return {false, "a name can have letters, digits, dots and dashes"};
    }
    if (!Card_Ready(&answer)) {
        return answer;
    }
    const std::string path = OUR_FOLDER "/" + words[2];
    if (words[1] == "remove" && words.size() == 3) {
        const bool gone = unlink(path.c_str()) == 0;
        rmdir(OUR_FOLDER);  // Only works if it is empty
        return {gone, gone ? "" : "there is no such file"};
    }
    int32_t offset = 0;
    std::string data;
    if (words[1] != "put" || words.size() != 5 || !Bench_Number(words[3], &offset) || offset < 0 ||
        !Bench_FromHex(words[4], &data)) {
        return {false, "file put <name> <offset> <hexadecimal bytes>, or file remove <name>"};
    }
    mkdir(OUR_FOLDER, 0777);
    FILE* const file = fopen(path.c_str(), offset == 0 ? "wb" : "r+b");
    if (file == nullptr) {
        return {false, "cannot open the file"};
    }
    bool written = fseek(file, offset, SEEK_SET) == 0 && fwrite(data.data(), 1, data.size(), file) == data.size();
    written = fclose(file) == 0 && written;
    return {written, written ? "" : "cannot write the file"};
}

// How many files are on the card, and a checksum of their names, sizes, times and first bytes. Shows if any changed
BenchAnswer Bench_Card(const BenchWords&) {
    BenchAnswer answer;
    if (!Card_Ready(&answer)) {
        return answer;
    }
    uint32_t files = 0;
    uint64_t bytes = 0;
    uint32_t sum = 0;  // The order in which they are found does not matter
    std::vector<std::string> folders = {CARD};
    while (!folders.empty()) {
        const std::string folder = folders.back();
        folders.pop_back();
        DIR* const open = opendir(folder.c_str());
        if (open == nullptr) {
            return {false, "cannot read a folder"};
        }
        while (const dirent* entry = readdir(open)) {  // NOLINT(concurrency-mt-unsafe): no other task has this folder open
            const std::string path = folder + "/" + entry->d_name;
            struct stat about = {};
            if (stat(path.c_str(), &about) != 0) {
                closedir(open);
                return {false, "cannot read about a file"};
            }
            if (S_ISDIR(about.st_mode)) {
                folders.push_back(path);
                continue;
            }
            std::string start(512, '\0');
            FILE* const file = fopen(path.c_str(), "rb");
            start.resize(file == nullptr ? 0 : fread(start.data(), 1, start.size(), file));
            if (file != nullptr) {
                fclose(file);
            }
            files++;
            bytes += (uint64_t)about.st_size;
            start += Bench_Format(" %lld %lld ", (long long)about.st_size, (long long)about.st_mtime);
            start += path;
            sum += Bench_Checksum(start);
        }
        closedir(open);
        Bench_SendEvents();
    }
    return {true, Bench_Format("files=%lu kilobytes=%llu checksum=%08lx", (unsigned long)files,
                               (unsigned long long)(bytes / 1024), (unsigned long)sum)};
}

// ---- Stored data ----

static constexpr char SECRET_KEY[] = "bench";
static constexpr char SECRET_FILE[] = "bench.txt";

// Stores a text with the settings and with the user's data, as a password or a to-do would be. A factory reset must
// erase both. Without a text it says whether they are there.
BenchAnswer Bench_Secret(const BenchWords& words) {
    if (words.size() == 2) {
        const bool stored = SettingsStore_Write(SECRET_KEY, words[1]) && Storage_Save(SECRET_FILE, words[1]);
        return {stored, stored ? "" : "could not store it"};
    }
    std::string text;
    const bool setting = SettingsStore_Read(SECRET_KEY, &text);
    const bool file = Storage_Load(SECRET_FILE, &text) != STORAGE_NO_FILE;
    return {true, Bench_Format("setting=%d file=%d", setting, file)};
}

// What MailboxService has stored once the to-do list was finished 7 days in a row
BenchAnswer Bench_Unlock(const BenchWords&) {
    const bool stored = Storage_Save("mailbox.txt", "mailbox 1\nunlocked\n");
    return {stored, stored ? "" : "could not store it"};
}

// ---- The clock ----

BenchAnswer Bench_Clock(const BenchWords& words) {
    int32_t utc = 0;
    if (words.size() == 3 && words[1] == "set" && Bench_Number(words[2], &utc)) {
        const bool set = Clock_Set(utc);
        return {set, set ? "" : "not a time from 2026 on"};
    }
    if (words.size() == 2 && words[1] == "forget") {
        const uint8_t nothing = 0;
        const bool failed = I2C_Write(PCF85063_ADDRESS, RTC_RAM_by_ADDR, &nothing, 1);
        return {!failed, failed ? "the clock chip did not answer" : ""};
    }
    if (words.size() != 1) {
        return {false, "clock, clock set <seconds since 1970>, or clock forget"};
    }
    timeval now = {};
    gettimeofday(&now, nullptr);
    const struct tm local = Clock_ToLocal(now.tv_sec);
    char text[32];
    strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%S", &local);
    time_t trusted = 0;
    return {true, Bench_Format("unix=%lld ms=%d trusted=%d local=%s", (long long)now.tv_sec, (int)(now.tv_usec / 1000),
                               Clock_Now(&trusted) ? 1 : 0, text)};
}
#endif
