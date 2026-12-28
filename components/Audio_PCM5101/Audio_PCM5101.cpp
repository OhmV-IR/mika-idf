#include "Audio_PCM5101.h"

#include <cstdio>
#include <initializer_list>

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_rom_gpio.h"
#include "soc/gpio_sig_map.h"

// Together 60 ms at 48000 Hz. Nothing can add samples while flash is erased, which takes about 45 ms.
// CONFIG_I2S_ISR_IRAM_SAFE keeps the buffers going round during that time.
static constexpr uint32_t BUFFERS = 8;
static constexpr uint32_t WRITE_TIMEOUT_MS = 1000;

static i2s_chan_handle_t s_channel = NULL;
static uint32_t s_rate = 48000;
static SpeakerPlace s_place = SPEAKER_AMPLIFIER;

static bool Check(esp_err_t result, const char* action) {
  if (result != ESP_OK) {
    printf("Speaker: could not %s (%s)\n", action, esp_err_to_name(result));
  }
  return result == ESP_OK;
}

bool Speaker_Init() {
  i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  channel.dma_desc_num = BUFFERS;
  channel.dma_frame_num = SPEAKER_BUFFER_FRAMES;
  channel.auto_clear = true;  // Silence when nothing is written, instead of repeating the last buffers
  if (!Check(i2s_new_channel(&channel, &s_channel, NULL), "get an I2S channel")) {
    s_channel = NULL;
    return false;
  }

  i2s_std_config_t config = {};
  config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(s_rate);
  config.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
  config.gpio_cfg.mclk = I2S_GPIO_UNUSED;  // The DAC makes its own from BCK
  config.gpio_cfg.bclk = (gpio_num_t)SPEAKER_BCK_PIN;
  config.gpio_cfg.ws = (gpio_num_t)SPEAKER_LRCK_PIN;
  config.gpio_cfg.dout = (gpio_num_t)SPEAKER_DATA_PIN;
  config.gpio_cfg.din = I2S_GPIO_UNUSED;
  if (Check(i2s_channel_init_std_mode(s_channel, &config), "set up I2S") &&
      Check(i2s_channel_enable(s_channel), "start I2S")) {
    return true;
  }
  i2s_del_channel(s_channel);
  s_channel = NULL;
  return false;
}

// Once these are all accepted, everything before them has been played
static bool Play_All() {
  static const int32_t SILENCE[SPEAKER_BUFFER_FRAMES * 2] = {};
  for (uint32_t i = 0; i < BUFFERS; i++) {
    if (!Speaker_Write(SILENCE, SPEAKER_BUFFER_FRAMES)) {
      return false;
    }
  }
  return true;
}

bool Speaker_SetSampleRate(uint32_t hz) {
  if (s_channel == NULL) {
    return false;
  }
  if (hz == s_rate) {
    return true;
  }
  if (!Play_All()) {
    return false;
  }
  if (!Check(i2s_channel_disable(s_channel), "pause I2S")) {
    return false;
  }
  i2s_std_clk_config_t clock = I2S_STD_CLK_DEFAULT_CONFIG(hz);
  const bool changed = Check(i2s_channel_reconfig_std_clock(s_channel, &clock), "change the sample rate");
  if (changed) {
    s_rate = hz;
  }
  return Check(i2s_channel_enable(s_channel), "restart I2S") && changed;
}

// The I2S driver knows one pin for each signal, but the chip can send a signal to any number of them. The driver keeps no
// track of that and changes nothing about pins later, not even with another sample rate.
static void Connect_Pin(int pin, uint32_t signal) {
  gpio_set_level((gpio_num_t)pin, 0);  // What it gives without a signal
  gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
  esp_rom_gpio_connect_out_signal(pin, signal, false, false);
}

bool Speaker_SendTo(SpeakerPlace place) {
  if (s_channel == NULL) {
    return false;
  }
  if (place == s_place) {
    return true;
  }
  if (!Play_All()) {
    return false;
  }
  s_place = place;
  if (place == SPEAKER_HEADER) {
    Connect_Pin(SPEAKER_DATA_PIN, SIG_GPIO_OUT_IDX);  // The DAC keeps its clocks, so it does not click, and plays zeros
    Connect_Pin(HEADER_DATA_PIN, I2S0O_SD_OUT_IDX);
    Connect_Pin(HEADER_LRCK_PIN, I2S0O_WS_OUT_IDX);
    Connect_Pin(HEADER_BCK_PIN, I2S0O_BCK_OUT_IDX);
  } else {
    // Not driven at all, because the chip may be off now
    for (const int pin : {HEADER_BCK_PIN, HEADER_LRCK_PIN, HEADER_DATA_PIN}) {
      esp_rom_gpio_connect_out_signal(pin, SIG_GPIO_OUT_IDX, false, false);
      gpio_set_direction((gpio_num_t)pin, GPIO_MODE_DISABLE);
    }
    Connect_Pin(SPEAKER_DATA_PIN, I2S0O_SD_OUT_IDX);
  }
  return true;
}

bool Speaker_Write(const int32_t* samples, size_t frames) {
  if (s_channel == NULL) {
    return false;
  }
  size_t written = 0;
  return Check(i2s_channel_write(s_channel, samples, frames * 2 * sizeof(int32_t), &written, WRITE_TIMEOUT_MS), "play");
}
