#include "ScreenCapture.h"
#include <stdio.h>
#include <string.h>

#define RAW_MAX (SCREEN_CAPTURE_MAX_WIDTH * 2)

/* Static to keep the 8 KB Arduino loop stack free; captures never overlap. */
static uint8_t data[RAW_MAX];
static char line[64 + (RAW_MAX + 2) / 3 * 4];

static uint32_t crc32(const char * s, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    while(len--) {
        crc ^= (uint8_t)*s++;
        for(int i = 0; i < 8; i++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static size_t base64(const uint8_t * in, size_t len, char * out)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char * p = out;
    for(size_t i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if(i + 1 < len) v |= (uint32_t)in[i + 1] << 8;
        if(i + 2 < len) v |= in[i + 2];
        *p++ = digits[v >> 18];
        *p++ = digits[(v >> 12) & 63];
        *p++ = i + 1 < len ? digits[(v >> 6) & 63] : '=';
        *p++ = i + 2 < len ? digits[v & 63] : '=';
    }
    return (size_t)(p - out);
}

/* Returns the encoded size, or 0 if raw pixels would be no larger. */
static size_t run_length(const uint16_t * px, int w)
{
    size_t n = 0;
    for(int i = 0; i < w;) {
        int run = 1;
        while(i + run < w && run < 255 && px[i + run] == px[i]) run++;
        if(n + 3 >= (size_t)w * 2) return 0;
        data[n++] = (uint8_t)run;
        data[n++] = (uint8_t)(px[i] & 0xFF);
        data[n++] = (uint8_t)(px[i] >> 8);
        i += run;
    }
    return n;
}

void ScreenCapture_Begin(int width, int height, screen_capture_write_t write, void * ctx)
{
    snprintf(line, sizeof(line), "\n@SHOT BEGIN %d %d\n", width, height);
    write(line, ctx);
}

void ScreenCapture_Tile(int x, int y, int w, int h, const uint16_t * pixels, screen_capture_write_t write, void * ctx)
{
    if(w <= 0 || w > SCREEN_CAPTURE_MAX_WIDTH) return;
    for(int row = 0; row < h; row++, pixels += w) {
        char kind = 'L';
        size_t n = run_length(pixels, w);
        if(n == 0) {
            kind = 'R';
            for(int i = 0; i < w; i++) {
                data[n++] = (uint8_t)(pixels[i] & 0xFF);
                data[n++] = (uint8_t)(pixels[i] >> 8);
            }
        }
        size_t len = (size_t)snprintf(line, sizeof(line), "@S %d %d %d %c ", x, y + row, w, kind);
        len += base64(data, n, line + len);
        snprintf(line + len, sizeof(line) - len, " %08lx\n", (unsigned long)crc32(line + 3, len - 3));
        write(line, ctx);
    }
}

void ScreenCapture_End(screen_capture_write_t write, void * ctx)
{
    write("@SHOT END\n", ctx);
}
