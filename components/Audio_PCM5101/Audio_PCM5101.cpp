#include "Audio_PCM5101.h"

#include <cstdio>

#include "driver/i2s_std.h"

// Together 60 ms at 48000 Hz. Nothing can add samples while flash is erased, which takes about 45 ms.
// CONFIG_I2S_ISR_IRAM_SAFE keeps the buffers going round during that time.
static constexpr uint32_t BUFFERS = 8;
static constexpr uint32_t WRITE_TIMEOUT_MS = 1000;

static i2s_chan_handle_t s_channel = NULL;
static uint32_t s_rate = 48000;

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

bool Speaker_SetSampleRate(uint32_t hz) {
  if (s_channel == NULL) {
    return false;
  }
  if (hz == s_rate) {
    return true;
  }
  // Once these are all accepted, everything before them has been played
  static const int32_t SILENCE[SPEAKER_BUFFER_FRAMES * 2] = {};
  for (uint32_t i = 0; i < BUFFERS; i++) {
    if (!Speaker_Write(SILENCE, SPEAKER_BUFFER_FRAMES)) {
      return false;
    }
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

bool Speaker_Write(const int32_t* samples, size_t frames) {
  if (s_channel == NULL) {
    return false;
  }
  size_t written = 0;
  return Check(i2s_channel_write(s_channel, samples, frames * 2 * sizeof(int32_t), &written, WRITE_TIMEOUT_MS), "play");
}
