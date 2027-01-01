/**
 * Tests the screens of firmware that leaves features out, see docs/configuration.md. Run by check.py --test with
 * sdkconfig.minimal, which leaves out everything.
 *   ui_features [--out DIR]
 * Starts as the firmware does, opens and closes every screen that is left, and then touches the display at random, which
 * must neither crash nor leave any memory behind. With --out it also writes a picture of each screen, NAME.ppm.
 *
 * scenarios.c has the callbacks. Its scenarios are not used, and are left out by the linker with what they need.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui_sim.h"
#include "ui.h"

#define W 360
#define H 360
#define TICK_MS 10
#define TOUCHES 3000

static int s_errors;
static lv_color_t s_buf1[W * H / 10], s_buf2[W * H / 10];
static lv_color_t s_shown[H][W];
static lv_indev_data_t s_finger;

void ui_sim_assert(const char * file, int line)
{
    printf("  LVGL assert at %s:%d (often: the LVGL heap is full)\n", file, line);
    exit(3);
}

void ui_sim_error(const char * format, ...)
{
    va_list args;
    va_start(args, format);
    fputs("  error: ", stdout);
    vprintf(format, args);
    putchar('\n');
    va_end(args);
    s_errors++;
}

void ui_sim_name(lv_obj_t * obj, const char * name)
{
    (void)obj;
    (void)name;
}

static void flush(lv_disp_drv_t * drv, const lv_area_t * area, lv_color_t * pixels)
{
    const int width = lv_area_get_width(area);
    for(int y = area->y1; y <= area->y2; y++, pixels += width) {
        memcpy(&s_shown[y][area->x1], pixels, width * sizeof(lv_color_t));
    }
    lv_disp_flush_ready(drv);
}

static void read_finger(lv_indev_drv_t * drv, lv_indev_data_t * data)
{
    (void)drv;
    *data = s_finger;
}

static void wait(uint32_t ms)
{
    for(uint32_t t = 0; t < ms; t += TICK_MS) {
        lv_tick_inc(TICK_MS);
        lv_timer_handler();
    }
}

/* What the services always have to tell, as in main/impl/UiTask.cpp */
static void opened(void)
{
    ui_theme_set(CONFIG_MIKA_DEFAULT_COLOUR);
    ui_AboutScreen_set_version("1");
    ui_QuickSettingsScreen_set_brightness(60);
    ui_DisplaySettingsScreen_set_brightness(60);
    ui_DisplaySettingsScreen_set_times(20, 300);
    ui_ClockScreen_set_time(9, 41);
    ui_ClockSettingsScreen_refresh();
    ui_TimezoneScreen_refresh();
    const ui_storage_t storage = { .card = UI_CARD_NONE, .internal_ready = true, .internal_used_kb = 60,
                                   .internal_free_kb = 900 };
    ui_StorageScreen_set(&storage);
#if FEATURE_SOUND
    ui_QuickSettingsScreen_set_volume_limit(100);
    ui_QuickSettingsScreen_set_volume(50, false);
#endif
#if CONFIG_MIKA_WIFI
    ui_QuickSettingsScreen_set_wifi(UI_QUICK_WIFI_CONNECTED);
#endif
#if CONFIG_MIKA_BATTERY
    ui_AboutScreen_set_battery(80);
#endif
#if FEATURE_PLAYBACK && CONFIG_MIKA_BATTERY
    ui_NowPlayingScreen_set_battery(80);
#endif
#if FEATURE_PLAYBACK && CONFIG_MIKA_WIFI
    ui_NowPlayingScreen_set_wifi(UI_QUICK_WIFI_CONNECTED);
#endif
}

static void write_picture(const char * folder, const char * name)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s.ppm", folder, name);
    FILE * file = fopen(path, "wb");
    if(!file) {
        printf("  cannot write %s\n", path);
        exit(2);
    }
    fprintf(file, "P6\n%d %d\n255\n", W, H);
    for(int i = 0; i < W * H; i++) {
        const uint32_t color = lv_color_to32(s_shown[i / W][i % W]);
        fputc((int)(color >> 16 & 0xFF), file);
        fputc((int)(color >> 8 & 0xFF), file);
        fputc((int)(color & 0xFF), file);
    }
    fclose(file);
}

/* The same numbers each time and on every PC */
static int number_below(int limit)
{
    static uint32_t state = 1;
    state = state * 1103515245u + 12345u;
    return (int)((state >> 16) % (uint32_t)limit);
}

/* A tap, or a swipe to somewhere else */
static void touch_somewhere(void)
{
    const int x0 = number_below(W), y0 = number_below(H);
    const bool swipes = number_below(4) == 0;
    const int x1 = swipes ? number_below(W) : x0, y1 = swipes ? number_below(H) : y0;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    for(int i = 0; i <= 5; i++) {
        s_finger.point.x = (lv_coord_t)(x0 + (x1 - x0) * i / 5);
        s_finger.point.y = (lv_coord_t)(y0 + (y1 - y0) * i / 5);
        wait(20);
    }
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(number_below(3) == 0 ? 500 : 50);
}

int main(int argc, char ** argv)
{
    const char * const out = argc == 3 && strcmp(argv[1], "--out") == 0 ? argv[2] : NULL;
    if(argc != 1 && !out) {
        fprintf(stderr, "usage: ui_features [--out DIR]\n");
        return 2;
    }

    lv_init();
    static lv_disp_draw_buf_t draw_buf;
    static lv_disp_drv_t display;
    lv_disp_draw_buf_init(&draw_buf, s_buf1, s_buf2, W * H / 10);
    lv_disp_drv_init(&display);
    display.hor_res = W;
    display.ver_res = H;
    display.flush_cb = flush;
    display.draw_buf = &draw_buf;
    lv_disp_drv_register(&display);
    static lv_indev_drv_t touch;
    lv_indev_drv_init(&touch);
    touch.type = LV_INDEV_TYPE_POINTER;
    touch.read_cb = read_finger;
    lv_indev_drv_register(&touch);

    ui_sim_opened = opened;
    ui_init();
    wait(500);
    ui_startup_done();
    wait(500);
    if(!ui_is_open(&UI_HOME)) {
        printf("  the home screen did not open\n");
        s_errors++;
    }

    int count = 0;
    const ui_screen_t * screen;
    while((screen = ui_test_screen((size_t)count)) != NULL) {
        ui_MessageDialog_close();  /* Or it would stay over the others, as would LowBatteryScreen */
        ui_close_message();
        ui_show_screen(screen->name);
        wait(1000);
        if(!ui_is_open(screen)) {
            printf("  %s did not open\n", screen->name);
            s_errors++;
        }
        if(out) write_picture(out, screen->name);
        count++;
    }

    int32_t blocks = 0, bytes = 0;
    if(!ui_test_open_close(20, NULL, wait, &blocks, &bytes)) {
        printf("  opening and closing every screen left %d blocks and %d bytes behind\n", (int)blocks, (int)bytes);
        s_errors++;
    }
    for(int i = 0; i < TOUCHES; i++) touch_somewhere();
    printf("%d screens of firmware without some features, and %d touches: %s\n", count, TOUCHES, s_errors ? "FAILED" : "ok");
    return s_errors ? 1 : 0;
}
