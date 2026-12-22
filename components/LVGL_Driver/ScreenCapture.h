/**
 * Encodes screen tiles as text lines for sending over serial.
 * Plain C with no ESP-IDF or LVGL calls, so tools/ui_check tests it on a PC.
 *
 *   @SHOT BEGIN <width> <height>
 *   @S <x> <y> <pixels> <R|L> <base64> <crc32>     one line per tile row
 *   @SHOT END
 *
 * Pixels are little-endian RGB565. R is raw, L is run-length encoded as
 * (count byte, pixel). The CRC covers everything after "@S " up to the last space.
 */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SCREEN_CAPTURE_MAX_WIDTH 360

typedef void (*screen_capture_write_t)(const char * line, void * ctx);

void ScreenCapture_Begin(int width, int height, screen_capture_write_t write, void * ctx);
void ScreenCapture_Tile(int x, int y, int w, int h, const uint16_t * pixels, screen_capture_write_t write, void * ctx);
void ScreenCapture_End(screen_capture_write_t write, void * ctx);

#ifdef __cplusplus
}
#endif
