#include "MikaSound.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static constexpr gpio_num_t CLOCK_PIN = GPIO_NUM_26;
static constexpr gpio_num_t SIDE_PIN = GPIO_NUM_25;  // Low for the left sample, high for the right
static constexpr gpio_num_t DATA_PIN = GPIO_NUM_33;

static constexpr size_t PIECE_FRAMES = 240;  // 5 ms at 48000 Hz
static constexpr uint32_t PIECES = 8;        // Nothing is read while flash is erased, which takes up to about 45 ms
static constexpr uint32_t SILENT_AFTER_MS = 100;
// Above the rest of this firmware, on the core that Bluetooth does not use
static constexpr UBaseType_t PRIORITY = 20;
static constexpr BaseType_t CORE = 1;

static i2s_chan_handle_t s_channel;
static Retimer s_retimer;

// The longest time between two calls of MikaSound_Read, in this minute and in the one before
static std::atomic<int64_t> s_read_at = 0;  // 0 if the headphones took no sound just before
static std::atomic<uint32_t> s_gap_ms = 0;
static uint32_t s_gap_before_ms = 0;        // These two are only for MikaSound_Health
static int64_t s_minute_start = 0;

static bool Check(esp_err_t result, const char* action) {
    if (result != ESP_OK) {
        printf("Sound from Mika: could not %s (%s)\n", action, esp_err_to_name(result));
    }
    return result == ESP_OK;
}

static bool Open() {
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_SLAVE);
    channel.dma_desc_num = PIECES;
    channel.dma_frame_num = PIECE_FRAMES;
    if (!Check(i2s_new_channel(&channel, nullptr, &s_channel), "get an I2S channel")) {
        return false;
    }
    i2s_std_config_t config = {};
    // The highest rate that Mika uses. This side only needs a clock of its own that is fast enough for it
    config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(96000);
    config.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    config.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    config.gpio_cfg.bclk = CLOCK_PIN;
    config.gpio_cfg.ws = SIDE_PIN;
    config.gpio_cfg.dout = I2S_GPIO_UNUSED;
    config.gpio_cfg.din = DATA_PIN;
    if (!Check(i2s_channel_init_std_mode(s_channel, &config), "set up I2S")) {
        return false;
    }
    for (const gpio_num_t pin : {CLOCK_PIN, SIDE_PIN, DATA_PIN}) {
        gpio_set_pull_mode(pin, GPIO_PULLDOWN_ONLY);  // Quiet while Mika does not drive them, as during an alarm
    }
    return Check(i2s_channel_enable(s_channel), "start I2S");
}

// Waits for the start of a frame again. Without it, left and right could be swapped after the clock stopped halfway
static void Listen_Again() {
    Check(i2s_channel_disable(s_channel), "stop I2S");
    Check(i2s_channel_enable(s_channel), "start I2S again");
    s_retimer.ClockStopped();
}

static void Listen(void*) {
    static int32_t s_samples[PIECE_FRAMES * 2];
    static Frame s_frames[PIECE_FRAMES];
    bool fresh = true;  // Nothing has arrived since Listen_Again
    while (true) {
        size_t bytes = 0;
        const esp_err_t result = i2s_channel_read(s_channel, s_samples, sizeof(s_samples), &bytes, SILENT_AFTER_MS);
        const size_t frames = bytes / (2 * sizeof(int32_t));
        for (size_t i = 0; i < frames; i++) {
            s_frames[i] = {static_cast<int16_t>(s_samples[i * 2] >> 16), static_cast<int16_t>(s_samples[i * 2 + 1] >> 16)};
        }
        const bool new_rate = frames > 0 && s_retimer.Write(s_frames, frames, esp_timer_get_time());
        if (frames > 0) {
            fresh = false;
        }
        if (new_rate || (result == ESP_ERR_TIMEOUT && !fresh)) {
            Listen_Again();
            fresh = true;
        } else if (result != ESP_OK && result != ESP_ERR_TIMEOUT) {
            Check(result, "listen");
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
}

bool MikaSound_Start() {
    if (!s_retimer.Init()) {
        printf("Sound from Mika: too little memory\n");
        return false;
    }
    return Open() && xTaskCreatePinnedToCore(Listen, "Mika sound", 3072, nullptr, PRIORITY, nullptr, CORE) == pdPASS;
}

void MikaSound_Read(Frame* out, size_t count) {
    const int64_t now = esp_timer_get_time();
    const int64_t before = s_read_at.exchange(now);
    if (before != 0) {
        const auto gap_ms = static_cast<uint32_t>((now - before) / 1000);
        if (gap_ms > s_gap_ms) {
            s_gap_ms = gap_ms;
        }
    }
    s_retimer.Read(out, count);
}

void MikaSound_Pause() {
    s_read_at = 0;
    s_retimer.Pause();
}

void MikaSound_Health(LinkStatus* status) {
    const int64_t now = esp_timer_get_time();
    if (now - s_minute_start > 60 * 1000 * 1000) {
        s_minute_start = now;
        s_gap_before_ms = s_gap_ms.exchange(0);
    }
    const RetimerStatus sound = s_retimer.Status();
    const auto short_number = [](uint32_t number) { return static_cast<uint16_t>(std::min<uint32_t>(number, UINT16_MAX)); };
    status->ran_empty = short_number(sound.ran_empty);
    status->overflowed = short_number(sound.overflowed);
    status->longest_gap = short_number(std::max<uint32_t>(s_gap_before_ms, s_gap_ms));
    status->rate = sound.rate;
}
