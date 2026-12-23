#include "Screenshot.h"

#if CONFIG_UI_SCREENSHOT
#include <stdlib.h>
#include <string.h>
#include "driver/usb_serial_jtag.h"
#include "LVGL_Driver.h"
#include "ScreenCapture.h"

// Uses the chip's native USB port directly: on this board the USB-C connector goes
// there, while Arduino's Serial goes to UART0 on the pin header.

// Implement this in main/ui/ui.c to let "screen <name>" switch screens
extern "C" __attribute__((weak)) bool ui_show_screen(const char *name);
extern "C" __attribute__((weak)) bool ui_test_open_close(int times, const void *extra, void (*wait)(uint32_t ms), int32_t *blocks, int32_t *bytes);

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

static void Run_Command(const char *command)
{
  host_gone = false;
  if (strcmp(command, "shot") == 0) {
    Send_Screenshot();
  } else if (strncmp(command, "openclose ", 10) == 0 && ui_test_open_close) {
    Test_Open_Close(atoi(command + 10));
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
  if (area->y2 == lv_disp_get_ver_res(NULL) - 1) frames++;
  if (!capturing) return;
  ScreenCapture_Tile(area->x1, area->y1, lv_area_get_width(area), lv_area_get_height(area),
                     reinterpret_cast<const uint16_t *>(color_p), Write_USB, NULL);
}
#endif
