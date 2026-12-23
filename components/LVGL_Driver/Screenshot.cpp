#include "Screenshot.h"

#if CONFIG_UI_SCREENSHOT
#include <stdlib.h>
#include <string.h>
#include "driver/usb_serial_jtag.h"
#include "esp_timer.h"
#include "LVGL_Driver.h"
#include "ScreenCapture.h"

// Uses the chip's native USB port directly: on this board the USB-C connector goes
// there, while Arduino's Serial goes to UART0 on the pin header.

// Implement this in main/ui/ui.c to let "screen <name>" switch screens
extern "C" __attribute__((weak)) bool ui_show_screen(const char *name);
extern "C" __attribute__((weak)) bool ui_test_open_close(int times, const void *extra, void (*wait)(uint32_t ms), int32_t *blocks, int32_t *bytes);
extern "C" __attribute__((weak)) void ui_test_slides(int times, void (*wait)(uint32_t ms), void (*picture)(bool starts), void (*slide)(bool starts));

static bool capturing = false;
static uint32_t frames = 0;
static bool host_gone = false;

static void Write_USB(const char *text, void *ctx)
{
  size_t left = strlen(text);
  while (left > 0 && !host_gone) {
    int sent = usb_serial_jtag_write_bytes(text, left, pdMS_TO_TICKS(500));
    if (sent <= 0) {
      host_gone = true; // don't freeze the UI if the PC stops reading
      return;
    }
    text += sent;
    left -= sent;
  }
}

static void Send_Screenshot(void)
{
  lv_refr_now(NULL); // flush pending changes so only the full redraw is captured
  ScreenCapture_Begin(lv_disp_get_hor_res(NULL), lv_disp_get_ver_res(NULL), Write_USB, NULL);
  capturing = true;
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(NULL);
  capturing = false;
  ScreenCapture_End(Write_USB, NULL);
}

static void Run_LVGL_For(uint32_t ms)
{
  uint32_t start = millis();
  while (millis() - start < ms) {
    Lvgl_Loop();
    vTaskDelay(pdMS_TO_TICKS(5)); // the same as loop() in main.cpp
  }
}

// Opens and closes every screen, and reports what that cost
static void Test_Open_Close(int times)
{
  size_t internal = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  size_t psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  frames = 0;
  uint32_t start = millis();
  int32_t blocks, bytes;
  bool passed = ui_test_open_close(times, NULL, Run_LVGL_For, &blocks, &bytes);
  uint32_t seconds = (millis() - start) / 1000;
  char report[260];
  snprintf(report, sizeof(report),
           "\n@TEST %s, %d times. LVGL heap: %d blocks never freed, %d bytes less free. Internal memory: %d bytes less free, "
           "PSRAM: %d. %u frames in %u s. %u bytes of stack never used\n",
           passed ? "No leak" : "LEAKS", times, (int)blocks, (int)bytes, (int)(internal - heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
           (int)(psram - heap_caps_get_free_size(MALLOC_CAP_SPIRAM)), (unsigned)frames, (unsigned)seconds,
           (unsigned)uxTaskGetStackHighWaterMark(NULL));
  Write_USB(report, NULL);
}

// ---- Measuring slides ----
// Times are in microseconds. The totals are of all slides together
struct Measured {
  bool sliding = false;
  int64_t picture_start = 0, slide_start = 0, frame_start = 0, frame_end = 0;
  LCD_Times lcd_start = {};
  uint32_t slides = 0, frames = 0;
  uint32_t taking_pictures = 0, sliding_for = 0, in_frames = 0, longest_gap = 0;
  LCD_Times lcd = {};
};
static Measured measured;

static void On_Picture(bool starts)
{
  int64_t now = esp_timer_get_time();
  if (starts) {
    measured.picture_start = now;
  } else {
    measured.taking_pictures += (uint32_t)(now - measured.picture_start);
  }
}

static void On_Slide(bool starts)
{
  int64_t now = esp_timer_get_time();
  LCD_Times lcd = LCD_Get_Times();
  measured.sliding = starts;
  if (starts) {
    measured.slide_start = measured.frame_end = now;
    measured.lcd_start = lcd;
  } else {
    measured.slides++;
    measured.sliding_for += (uint32_t)(now - measured.slide_start);
    measured.lcd.swapping += lcd.swapping - measured.lcd_start.swapping;
    measured.lcd.waiting += lcd.waiting - measured.lcd_start.waiting;
    measured.lcd.sending += lcd.sending - measured.lcd_start.sending;
  }
}

void Screenshot_Frame_Starts(lv_disp_drv_t *)
{
  measured.frame_start = esp_timer_get_time();
}

void Screenshot_Frame_Ends(void)
{
  frames++;
  if (!measured.sliding) return;
  int64_t now = esp_timer_get_time();
  measured.frames++;
  measured.in_frames += (uint32_t)(now - measured.frame_start);
  measured.longest_gap = LV_MAX(measured.longest_gap, (uint32_t)(now - measured.frame_end));
  measured.frame_end = now;
}

// Slides between two full screens, and reports what the time goes to
static void Test_Slides(int times)
{
  measured = Measured();
  ui_test_slides(times, Run_LVGL_For, On_Picture, On_Slide);
  if (measured.slides == 0 || measured.frames == 0) {
    Write_USB("\n@SLIDES BEGIN\nNothing slid\n@SLIDES END\n", NULL);
    return;
  }

  const float slides = measured.slides, ms_frame = measured.frames * 1000.0f;
  const uint32_t drawing = measured.in_frames - measured.lcd.swapping - measured.lcd.waiting;
  static char report[900];  // Static to keep the 8 KB loop stack free
  snprintf(report, sizeof(report),
           "\n@SLIDES BEGIN\n"
           "%u slides of %.0f ms, with %.1f frames each. Longest time between two frames: %.1f ms\n"
           "Before a slide:  %6.1f ms  making the pictures of the two screens\n"
           "Each frame:      %6.1f ms, which is\n"
           "                 %6.1f ms  drawing the pictures\n"
           "                 %6.1f ms  swapping the bytes of each pixel\n"
           "                 %6.1f ms  waiting for the display\n"
           "                 %6.1f ms  between frames: touch, events and the pause in loop()\n"
           "Sending a frame: %6.1f ms, mostly at the same time as the drawing\n"
           "Free internal memory: %u KB, largest block %u KB, lowest since startup %u KB\n"
           "@SLIDES END\n",
           (unsigned)measured.slides, measured.sliding_for / slides / 1000, measured.frames / slides,
           measured.longest_gap / 1000.0f, measured.taking_pictures / slides / 1000,
           measured.sliding_for / ms_frame, drawing / ms_frame, measured.lcd.swapping / ms_frame,
           measured.lcd.waiting / ms_frame, (measured.sliding_for - measured.in_frames) / ms_frame,
           measured.lcd.sending / ms_frame,
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024),
           (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024),
           (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
  Write_USB(report, NULL);
}

static void Run_Command(const char *command)
{
  host_gone = false;
  if (strcmp(command, "shot") == 0) {
    Send_Screenshot();
  } else if (strncmp(command, "openclose ", 10) == 0 && ui_test_open_close) {
    Test_Open_Close(atoi(command + 10));
  } else if (strncmp(command, "slides ", 7) == 0 && ui_test_slides) {
    Test_Slides(atoi(command + 7));
  } else if (strncmp(command, "screen ", 7) == 0) {
    if (!ui_show_screen) {
      Write_USB("\n@SCREEN ERR ui_show_screen is not implemented\n", NULL);
    } else {
      Write_USB(ui_show_screen(command + 7) ? "\n@SCREEN OK\n" : "\n@SCREEN ERR unknown screen\n", NULL);
    }
  }
}

void Screenshot_Poll(void)
{
  static bool ready = false;
  static char command[64];
  static size_t length = 0;

  if (!ready) {
    usb_serial_jtag_driver_config_t config = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    config.tx_buffer_size = 4096;
    if (!usb_serial_jtag_is_driver_installed() && usb_serial_jtag_driver_install(&config) != ESP_OK) return;
    ready = true;
  }

  char c;
  while (usb_serial_jtag_read_bytes(&c, 1, 0) == 1) {
    if (c != '\n' && c != '\r') {
      if (length < sizeof(command) - 1) command[length++] = c;
      continue;
    }
    command[length] = '\0';
    length = 0;
    Run_Command(command);
  }
}

void Screenshot_Flush(const lv_area_t *area, const lv_color_t *color_p)
{
  if (!capturing) return;
  ScreenCapture_Tile(area->x1, area->y1, lv_area_get_width(area), lv_area_get_height(area),
                     reinterpret_cast<const uint16_t *>(color_p), Write_USB, NULL);
}
#endif
