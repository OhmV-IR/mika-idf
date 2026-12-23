/**
 * Tests for the screen manager, theme and fonts, with a pretend finger. Run by check.py --test.
 * Every screen in SCREENS in main/ui/ui.c is opened and closed 200 times, so new screens are tested too.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui_sim.h"
#include "ui.h"
#include "screens/ui_CurvedTitleTestScreens.h"

#define W 360
#define H 360
#define TICK_MS 10

static int s_failures;

#define CHECK(condition) do { \
        if(!(condition)) { \
            printf("  line %d: CHECK(%s) failed\n", __LINE__, #condition); \
            s_failures++; \
        } \
    } while(0)

void ui_sim_assert(const char * file, int line)
{
    printf("  LVGL assert at %s:%d (often: the LVGL heap is full)\n", file, line);
    exit(3);
}

void ui_sim_name(lv_obj_t * obj, const char * name)
{
    (void)obj;
    (void)name;
}

static bool s_expect_error;
static char s_error[256];

void ui_sim_error(const char * format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(s_error, sizeof(s_error), format, args);
    va_end(args);
    if(s_expect_error) return;
    printf("  error: %s\n", s_error);
    s_failures++;
}

/* ---- the device ---- */
static lv_color_t s_buf1[W * H / 10], s_buf2[W * H / 10];
static lv_indev_data_t s_finger;
static uint32_t s_most_screens, s_most_overlays;
static lv_color_t s_shown[H][W];  /* What is on the display */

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
        /* LVGL also counts the stage, which only holds pictures, and its two layers */
        const uint32_t screens = lv_disp_get_default()->screen_cnt - 3, overlays = lv_obj_get_child_cnt(lv_layer_top());
        s_most_screens = LV_MAX(s_most_screens, screens);
        s_most_overlays = LV_MAX(s_most_overlays, overlays);
    }
}

static void swipe_without_waiting(int x0, int y0, int x1, int y1)
{
    s_finger.state = LV_INDEV_STATE_PRESSED;
    for(int i = 0; i <= 10; i++) {
        s_finger.point.x = (lv_coord_t)(x0 + (x1 - x0) * i / 10);
        s_finger.point.y = (lv_coord_t)(y0 + (y1 - y0) * i / 10);
        wait(30);
    }
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(30);
}

static void swipe(int x0, int y0, int x1, int y1)
{
    swipe_without_waiting(x0, y0, x1, y1);
    wait(500);
}

#define SWIPE_LEFT()  swipe(280, 180, 80, 180)
#define SWIPE_RIGHT() swipe(80, 180, 280, 180)
#define SWIPE_DOWN()  swipe(180, 100, 180, 300)
#define SWIPE_UP()    swipe(180, 300, 180, 100)

/* ---- screens only the tests use ---- */
static int s_clicks, s_destroyed;
static lv_obj_t * s_list;

static void on_click(lv_event_t * e)
{
    (void)e;
    s_clicks++;
}

static void create_list(lv_obj_t * screen)
{
    s_list = lv_obj_create(screen);
    lv_obj_set_size(s_list, W, H);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    for(int i = 0; i < 20; i++) {
        lv_obj_t * row = lv_btn_create(s_list);
        lv_obj_set_size(row, 300, 50);
        lv_obj_add_event_cb(row, on_click, LV_EVENT_CLICKED, NULL);
    }
}

static void destroy_list(void) { s_destroyed++; }

static const ui_screen_t LIST = { .name = "List", .create = create_list, .destroy = destroy_list };

static void create_button(lv_obj_t * screen)
{
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_set_size(button, W, H);
    lv_obj_add_event_cb(button, on_click, LV_EVENT_CLICKED, NULL);
}

static const ui_screen_t BUTTON = { .name = "Button", .create = create_button };

static void open_clock(lv_event_t * e)
{
    (void)e;
    ui_open(&ui_ClockScreen);
}

static void create_dialog(lv_obj_t * screen)
{
    lv_obj_set_style_bg_opa(screen, LV_OPA_50, 0);
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_center(button);
    lv_obj_add_event_cb(button, open_clock, LV_EVENT_CLICKED, NULL);
}

static const ui_screen_t DIALOG = { .name = "Dialog", .create = create_dialog, .overlay = true };

/* ---- tests ---- */
static void Swiping_between_screens(void)
{
    CHECK(ui_is_open(&ui_WelcomeScreen));
    SWIPE_RIGHT();  /* Nothing to go back to */
    CHECK(ui_is_open(&ui_WelcomeScreen));
    SWIPE_LEFT();
    CHECK(ui_is_open(&ui_ClockScreen) && !ui_is_open(&ui_WelcomeScreen));
    SWIPE_LEFT();   /* The clock doesn't use it */
    CHECK(ui_is_open(&ui_ClockScreen));
    SWIPE_RIGHT();
    CHECK(ui_is_open(&ui_WelcomeScreen) && !ui_is_open(&ui_ClockScreen));
}

static void Swiping_down_opens_the_overlay_from_any_screen(void)
{
    const ui_screen_t * screens[] = { &ui_WelcomeScreen, &ui_ClockScreen, &BUTTON };
    for(int i = 0; i < 3; i++) {
        ui_open(screens[i]);
        wait(500);
        SWIPE_DOWN();
        CHECK(ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(screens[i]));
        SWIPE_DOWN();  /* Already open */
        CHECK(ui_is_open(&ui_QuickSettingsScreen));
        SWIPE_UP();
        CHECK(!ui_is_open(&ui_QuickSettingsScreen) && ui_is_open(screens[i]));
    }
    CHECK(s_clicks == 0);
}

static void A_scrolling_list_still_scrolls(void)
{
    ui_open(&LIST);
    wait(500);
    SWIPE_UP();
    CHECK(lv_obj_get_scroll_y(s_list) > 100);
    const lv_coord_t scrolled = lv_obj_get_scroll_y(s_list);
    swipe(180, 100, 180, 200);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen) && lv_obj_get_scroll_y(s_list) < scrolled);
    swipe(180, 10, 180, 200);
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    ui_back();
    wait(500);
    CHECK(ui_is_open(&LIST) && !ui_is_open(&ui_QuickSettingsScreen));
    swipe(180, 180, 180, 240);  /* The pull from the top must not be remembered */
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));
    CHECK(s_clicks == 0);
    const int destroyed = s_destroyed;
    ui_open(&ui_WelcomeScreen);
    CHECK(s_destroyed == destroyed + 1);
    wait(500);
}

static void Swiping_presses_nothing_but_tapping_does(void)
{
    ui_open(&BUTTON);
    wait(500);
    s_clicks = 0;
    SWIPE_LEFT();
    CHECK(s_clicks == 0);
    swipe(180, 180, 180, 180);
    CHECK(s_clicks == 1);
    ui_back();
    wait(500);
}

static void Back_returns_the_way_you_came(void)
{
    ui_open_now(&ui_WelcomeScreen);
    ui_open_now(&ui_ClockScreen);
    ui_open_now(&LIST);
    ui_open_now(&BUTTON);
    ui_open_now(&ui_ClockScreen);  /* Goes back, so List and Button are forgotten */
    ui_back();
    CHECK(ui_is_open(&ui_WelcomeScreen));
    ui_back();
    CHECK(ui_is_open(&ui_WelcomeScreen));
    for(int i = 0; i < 100; i++) {
        ui_open_now(&ui_ClockScreen);
        ui_open_now(&ui_WelcomeScreen);
    }
    ui_open(&ui_WelcomeScreen);
    wait(500);
}

static void Opening_during_a_slide(void)
{
    ui_open(&ui_ClockScreen);
    wait(50);
    ui_open(&ui_QuickSettingsScreen);
    wait(50);
    ui_open(&LIST);
    wait(50);
    ui_back();
    wait(50);
    ui_open(&ui_QuickSettingsScreen);
    wait(50);
    ui_back();
    ui_back();
    CHECK(ui_is_open(&ui_WelcomeScreen) && !ui_is_open(&ui_QuickSettingsScreen));
    swipe_without_waiting(280, 180, 80, 180);
    swipe_without_waiting(80, 180, 280, 180);
    swipe_without_waiting(180, 100, 180, 300);
    wait(500);
    ui_open_now(&ui_WelcomeScreen);
    CHECK(lv_obj_get_child_cnt(lv_layer_top()) == 0);
}

/* True if the display shows left, moved to the side by this many pixels, and right next to it */
static bool shows(lv_color_t left[H][W], lv_color_t right[H][W], int moved)
{
    for(int y = 0; y < H; y++) {
        if(memcmp(&s_shown[y][0], &left[y][moved], (W - moved) * sizeof(lv_color_t)) != 0) return false;
        if(memcmp(&s_shown[y][W - moved], &right[y][0], moved * sizeof(lv_color_t)) != 0) return false;
    }
    return true;
}

static void A_slide_shows_both_screens_as_they_are(void)
{
    static lv_color_t welcome[H][W], clock[H][W];
    ui_open_now(&ui_ClockScreen);
    wait(100);
    memcpy(clock, s_shown, sizeof(clock));
    ui_back();
    wait(500);
    memcpy(welcome, s_shown, sizeof(welcome));

    for(int back = 0; back < 2; back++) {
        if(back) ui_back();
        else ui_open(&ui_ClockScreen);
        int last = 0, positions = 0;
        for(int t = 0; t < 300; t += TICK_MS) {
            wait(TICK_MS);
            int moved = 0;
            while(moved <= W && !shows(welcome, clock, moved)) moved++;
            CHECK(moved <= W);  /* Nothing else may be visible, such as a gap between the pictures */
            if(moved != last) positions++;
            last = moved;
        }
        CHECK(last == (back ? 0 : W) && positions > 10);
    }
}

/* Runs first, because the very first slide starts from different positions than later ones */
static void The_overlay_slides_over_the_screen(void)
{
    static lv_color_t welcome[H][W], sliding[H][W];
    wait(100);
    memcpy(welcome, s_shown, sizeof(welcome));
    ui_open(&ui_QuickSettingsScreen);
    wait(100);
    memcpy(sliding, s_shown, sizeof(sliding));
    wait(400);
    int rows = 1;  /* How much of the overlay had come in from the top. s_shown is now the whole overlay */
    while(rows < H && (memcmp(sliding, s_shown[H - rows], (size_t)rows * sizeof(sliding[0])) != 0
                       || memcmp(sliding[rows], welcome[rows], (size_t)(H - rows) * sizeof(sliding[0])) != 0)) rows++;
    CHECK(rows < H);
    ui_back();
    wait(500);
    CHECK(memcmp(welcome, s_shown, sizeof(welcome)) == 0);
}

static void A_see_through_overlay_can_open_a_screen(void)
{
    ui_open(&DIALOG);
    CHECK(!lv_obj_has_flag(lv_obj_get_child(lv_layer_top(), 0), LV_OBJ_FLAG_HIDDEN));  /* Shown at once */
    wait(50);
    swipe(180, 180, 180, 180);
    CHECK(ui_is_open(&ui_ClockScreen) && !ui_is_open(&DIALOG));
    ui_back();
    wait(500);
}

static void Setters_and_names(void)
{
    ui_ClockScreen_set_time(1, 2);  /* Closed, so nothing happens */
    CHECK(ui_show_screen("ClockScreen") && ui_is_open(&ui_ClockScreen));
    ui_ClockScreen_set_time(0, 5);
    CHECK(strcmp(lv_label_get_text(lv_obj_get_child(lv_scr_act(), 0)), "12:05") == 0);
    CHECK(ui_show_screen("QuickSettingsScreen") && ui_is_open(&ui_QuickSettingsScreen));
    CHECK(!ui_show_screen("NoSuchScreen"));
    CHECK(ui_show_screen("WelcomeScreen") && !ui_is_open(&ui_QuickSettingsScreen));
}

static void Fonts_have_accented_letters(void)
{
    const lv_font_t * fonts[] = { &ui_font_mogra_12, &ui_font_mogra_14, &ui_font_mogra_15, &ui_font_mogra_17,
                                  &ui_font_mogra_19, &ui_font_mogra_20, &ui_font_mogra_23, &ui_font_mogra_28,
                                  &ui_font_mogra_30, &ui_font_mogra_34, &ui_font_mogra_38, &ui_font_mogra_39,
                                  &ui_font_festive_79 };
    const char * text = "Az09!? \xC2\xA0"                          /* and a no-break space */
                        "ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÑÒÓÔÕÖØÙÚÛÜÝßàáâãäåæçèéêëìíîïñòóôõöøùúûüýÿ"
                        "ĀāĄąĆćČčĎďĐđĒēĘęĚěĪīŁłŃńŇňŌōŐőŒœŘřŚśŞşŠšŤťŪūŮůŰűŸŹźŻżŽž" "–—‘’“”•…€";
    for(size_t f = 0; f < sizeof(fonts) / sizeof(fonts[0]); f++) {
        uint32_t i = 0, letter;
        while((letter = _lv_txt_encoded_next(text, &i)) != 0) {
            lv_font_glyph_dsc_t glyph;
            if(!lv_font_get_glyph_dsc(fonts[f], &glyph, letter, 0) || glyph.is_placeholder) {
                printf("  font %d has no U+%04X\n", (int)f, (unsigned)letter);
                s_failures++;
            }
        }
    }
}

/* LVGL draws from the pointer the decoder returns. If it is the image's own data, nothing was copied. */
static void Images_are_not_copied(void)
{
    static const uint8_t pixels[4 * 4 * 3];
    const lv_img_cf_t formats[] = { LV_IMG_CF_ALPHA_8BIT, LV_IMG_CF_TRUE_COLOR, LV_IMG_CF_TRUE_COLOR_ALPHA };  /* All that png2lvgl.py makes */
    for(int i = 0; i < 3; i++) {
        const lv_img_dsc_t image = { .header.cf = formats[i], .header.w = 4, .header.h = 4,
                                     .data_size = sizeof(pixels), .data = pixels };
        lv_img_decoder_dsc_t decoded;
        CHECK(lv_img_decoder_open(&decoded, &image, lv_color_black(), 0) == LV_RES_OK && decoded.img_data == pixels);
        lv_img_decoder_close(&decoded);
    }
}

/* Draws the open screen into memory, as a slide does, and counts the pixels of this colour */
static int count_pixels(lv_color_t color)
{
    static lv_color_t pixels[W * H];
    lv_img_dsc_t picture;
    CHECK(lv_snapshot_take_to_buf(lv_scr_act(), LV_IMG_CF_TRUE_COLOR, &picture, pixels, sizeof(pixels)) == LV_RES_OK);
    int count = 0;
    for(int i = 0; i < W * H; i++) count += pixels[i].full == color.full;
    return count;
}

static void Curved_title_is_in_the_picture_and_follows_the_theme(void)
{
    const lv_color_t blue = ui_colors.text_blue, red = lv_color_hex(0xFF0000);
    ui_open_now(&ui_CurvedTitleTestScreens[3]);
    CHECK(ui_CurvedTitle_drawings == 1);
    CHECK(count_pixels(blue) > 500 && count_pixels(red) == 0);
    ui_colors.text_blue = red;
    ui_theme_apply();
    CHECK(count_pixels(red) > 500 && count_pixels(blue) == 0);
    ui_colors.text_blue = blue;
    ui_theme_apply();
    ui_open_now(&ui_WelcomeScreen);
    CHECK(ui_CurvedTitle_drawings == 0);
}

static int s_draws;

static void count_draw(lv_event_t * e)
{
    (void)e;
    s_draws++;
}

static void Curved_title_is_not_drawn_again_while_nothing_changes(void)
{
    ui_open_now(&ui_CurvedTitleTestScreens[3]);
    lv_obj_t * title = lv_obj_get_child(lv_scr_act(), 0);
    lv_obj_add_event_cb(title, count_draw, LV_EVENT_DRAW_MAIN, NULL);
    wait(100);
    CHECK(s_draws > 0);
    s_draws = 0;
    wait(5000);
    CHECK(s_draws == 0);
    ui_open_now(&ui_WelcomeScreen);
}

static void Curved_title_without_memory_is_straight(void)
{
    ui_CurvedTitle_no_memory = true;
    for(int i = 0; i < UI_CURVED_TITLE_TEST_COUNT; i++) {
        ui_open(&ui_CurvedTitleTestScreens[i]);
        wait(500);
        CHECK(ui_is_open(&ui_CurvedTitleTestScreens[i]) && ui_CurvedTitle_drawings == 0);
        CHECK(count_pixels(ui_colors.text_blue) > 200);
    }
    ui_CurvedTitle_no_memory = false;
    ui_open_now(&ui_WelcomeScreen);
}

static void create_wrong_title(lv_obj_t * screen)
{
    ui_CurvedTitle_create(screen, &(ui_curved_title_t){ .text = "Messagés", .style = &ui_style_text_title, .size = 28.125f,
                                                        .x = 98, .y = 16, .width = 164, .height = 100 });
}

static void Curved_title_reports_a_missing_letter(void)
{
    static const ui_screen_t wrong = { .name = "Wrong title", .create = create_wrong_title };
    s_expect_error = true;
    ui_open_now(&wrong);
    s_expect_error = false;
    CHECK(strstr(s_error, "Messagés") && strstr(s_error, "U+00E9") && strstr(s_error, "make_fonts.py 56"));
    CHECK(ui_CurvedTitle_drawings == 0 && count_pixels(ui_colors.text_blue) > 200);  /* The device shows it straight */
    ui_open_now(&ui_WelcomeScreen);
}

/* A touch that ends without LVGL sending RELEASED must not be remembered */
static void wait_release_on_press(lv_event_t * e)
{
    (void)e;
    lv_indev_wait_release(lv_indev_get_act());
}

static void create_top_button(lv_obj_t * screen)
{
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_set_size(button, W, 40);
    lv_obj_add_event_cb(button, wait_release_on_press, LV_EVENT_PRESSED, NULL);
}

static const ui_screen_t TOP_BUTTON = { .name = "TopButton", .create = create_top_button };

static void Touches_at_the_top_are_forgotten_when_they_end(void)
{
    ui_open(&TOP_BUTTON);
    wait(500);
    swipe(180, 20, 180, 20);
    swipe(180, 150, 180, 150);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));

    ui_open_now(&ui_ClockScreen);
    s_finger.point.x = 180;
    s_finger.point.y = 20;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    wait(100);
    ui_open_now(&ui_WelcomeScreen);  /* Such as when an alarm rings, while the finger is lifted */
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(100);
    swipe(180, 150, 180, 150);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));
    ui_open_now(&ui_WelcomeScreen);
}

/* The finger starts on the bare screen and moves over a list */
static void create_low_list(lv_obj_t * screen)
{
    create_list(screen);
    lv_obj_set_pos(s_list, 0, 40);
}

static const ui_screen_t LOW_LIST = { .name = "LowList", .create = create_low_list };

static void Pulling_down_from_above_a_list(void)
{
    ui_open(&LOW_LIST);
    wait(500);
    swipe(180, 10, 180, 200);
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    ui_open_now(&ui_WelcomeScreen);
}

/* Such as an error message. The finger is still on the screen below it */
static void An_overlay_that_opens_during_a_touch_stays(void)
{
    const int start_y[] = { 10, 100 };  /* At the top edge, and lower down */
    for(int i = 0; i < 2; i++) {
        ui_open_now(&ui_WelcomeScreen);
        s_finger.point.x = 180;
        s_finger.point.y = (lv_coord_t)start_y[i];
        s_finger.state = LV_INDEV_STATE_PRESSED;
        wait(100);
        ui_open(&DIALOG);
        swipe(180, start_y[i], 180, start_y[i] + 190);
        CHECK(ui_is_open(&DIALOG) && !ui_is_open(&ui_QuickSettingsScreen));
    }
    ui_open_now(&ui_WelcomeScreen);
}

/* A drawing area over the whole screen, and one over the left half */
static int s_drawn;

static void on_draw(lv_event_t * e)
{
    (void)e;
    s_drawn++;
}

static lv_obj_t * add_drawing_area(lv_obj_t * screen, int width)
{
    lv_obj_t * area = lv_obj_create(screen);
    lv_obj_set_size(area, (lv_coord_t)width, H);
    lv_obj_clear_flag(area, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(area, on_draw, LV_EVENT_PRESSING, NULL);
    return area;
}

static void create_drawing(lv_obj_t * screen)
{
    lv_obj_t * inside = lv_obj_create(add_drawing_area(screen, W));
    lv_obj_set_size(inside, 100, 100);  /* Part of the drawing area, so protected too */
    lv_obj_add_flag(inside, LV_OBJ_FLAG_EVENT_BUBBLE);
}

static void create_half_drawing(lv_obj_t * screen) { add_drawing_area(screen, W / 2); }

static const ui_screen_t DRAWING = { .name = "Drawing", .create = create_drawing };
static const ui_screen_t HALF_DRAWING = { .name = "HalfDrawing", .create = create_half_drawing };

static void Dragging_a_widget_that_opted_out_is_not_a_swipe(void)
{
    ui_open(&DRAWING);
    wait(500);
    s_drawn = 0;
    swipe(180, 10, 180, 300);
    CHECK(ui_is_open(&DRAWING) && !ui_is_open(&ui_QuickSettingsScreen) && s_drawn >= 10);
    swipe(60, 30, 60, 300);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));
    SWIPE_DOWN();
    SWIPE_RIGHT();
    CHECK(ui_is_open(&DRAWING) && !ui_is_open(&ui_QuickSettingsScreen));

    ui_open_now(&HALF_DRAWING);
    wait(100);  /* LVGL places the widgets when it draws them */
    swipe(90, 10, 90, 300);
    CHECK(!ui_is_open(&ui_QuickSettingsScreen));
    swipe(270, 10, 270, 300);
    CHECK(ui_is_open(&ui_QuickSettingsScreen));
    ui_open_now(&ui_WelcomeScreen);
}

/* ---- the keyboard ---- */
static char s_typed[UI_KEYBOARD_MAX_LENGTH + 1];
static int s_confirmed;

static void on_confirmed(const char * text)
{
    s_confirmed++;
    lv_snprintf(s_typed, sizeof(s_typed), "%s", text);
    CHECK(!ui_is_open(&ui_KeyboardScreen));
}

static void open_keyboard(const char * text, int max_length, bool password)
{
    s_confirmed = 0;
    s_typed[0] = '\0';
    ui_KeyboardScreen_open(&(ui_keyboard_t){ .prompt = "Prompt", .text = text, .max_length = (uint16_t)max_length,
                                             .password = password, .confirmed = on_confirmed });
    wait(500);
    CHECK(ui_is_open(&ui_KeyboardScreen));
}

static void tap(int x, int y)
{
    s_finger.point.x = (lv_coord_t)x;
    s_finger.point.y = (lv_coord_t)y;
    s_finger.state = LV_INDEV_STATE_PRESSED;
    wait(50);
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(50);
}

#define TAP_SHIFT()  tap(48, 248)
#define TAP_DELETE() tap(300, 248)
#define TAP_PAGE()   tap(120, 308)
#define TAP_SPACE()  tap(183, 308)
#define TAP_SHOW()   tap(272, 43)
#define TAP_CANCEL() tap(87, 43)
#define TAP_RETURN() do { tap(246, 308); wait(500); } while(0)

static lv_obj_t * find_key(char character)
{
    lv_obj_t * screen = lv_obj_get_child(lv_layer_top(), 0);
    for(uint32_t i = 0; screen && i < lv_obj_get_child_cnt(screen); i++) {
        lv_obj_t * obj = lv_obj_get_child(screen, (int32_t)i);
        if(!lv_obj_check_type(obj, &lv_label_class) || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) continue;
        const char * text = lv_label_get_text(obj);
        if(text[0] == character && text[1] == '\0') return obj;
    }
    return NULL;
}

/* What the user reads above the keys */
static const char * shown_text(void)
{
    lv_obj_t * screen = lv_obj_get_child(lv_layer_top(), 0);
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(screen); i++) {
        lv_obj_t * obj = lv_obj_get_child(screen, (int32_t)i);
        if(lv_obj_get_child_cnt(obj) == 2) return lv_label_get_text(lv_obj_get_child(obj, 0));
    }
    return "";
}

static void type(const char * text)
{
    for(; *text; text++) {
        if(*text == ' ') {
            TAP_SPACE();
            continue;
        }
        lv_obj_t * key = find_key(*text);
        for(int i = 0; !key && i < 4; i++) {  /* Look on the other pages */
            if(i % 2 == 0) TAP_SHIFT();
            else TAP_PAGE();
            key = find_key(*text);
        }
        if(!key) {
            printf("  no key types '%c'\n", *text);
            s_failures++;
            continue;
        }
        tap((key->coords.x1 + key->coords.x2) / 2, (key->coords.y1 + key->coords.y2) / 2);
    }
}

static void Keyboard_types_every_password_character(void)
{
    char all[96] = "";
    for(int i = 0; i < 95; i++) all[i] = (char)(' ' + i);
    open_keyboard(NULL, 127, true);
    type(all);
    TAP_RETURN();
    CHECK(s_confirmed == 1 && strcmp(s_typed, all) == 0);
    CHECK(!ui_is_open(&ui_KeyboardScreen) && ui_is_open(&ui_WelcomeScreen));
}

static void Keyboard_stops_at_the_maximum_length(void)
{
    open_keyboard(NULL, 5, false);
    type("abcdefg");
    TAP_RETURN();
    CHECK(strcmp(s_typed, "abcde") == 0);
    open_keyboard("abcdefg", 5, false);
    TAP_RETURN();
    CHECK(strcmp(s_typed, "abcde") == 0);
    open_keyboard(NULL, 0, false);  /* As long as possible */
    for(int i = 0; i < UI_KEYBOARD_MAX_LENGTH + 3; i++) TAP_SPACE();
    TAP_RETURN();
    CHECK(strlen(s_typed) == UI_KEYBOARD_MAX_LENGTH);
}

static void Keyboard_hides_and_shows_a_password(void)
{
    open_keyboard(NULL, 63, true);
    type("aB1");
    CHECK(strcmp(shown_text(), "•••") == 0);
    TAP_SHOW();
    CHECK(strcmp(shown_text(), "aB1") == 0);
    TAP_SHOW();
    CHECK(strcmp(shown_text(), "•••") == 0);
    TAP_RETURN();
    CHECK(strcmp(s_typed, "aB1") == 0);
}

/* The end of the text and the cursor stay inside the field */
static void Keyboard_shows_the_end_of_long_text(void)
{
    open_keyboard(NULL, 63, false);
    for(int i = 0; i < 62; i++) {
        TAP_SPACE();
        lv_obj_t * screen = lv_obj_get_child(lv_layer_top(), 0), * field = NULL;
        for(uint32_t c = 0; c < lv_obj_get_child_cnt(screen); c++) {
            if(lv_obj_get_child_cnt(lv_obj_get_child(screen, (int32_t)c)) == 2) field = lv_obj_get_child(screen, (int32_t)c);
        }
        const lv_area_t * label = &lv_obj_get_child(field, 0)->coords, * cursor = &lv_obj_get_child(field, 1)->coords;
        CHECK(cursor->x1 == label->x2 + 1 && cursor->x2 <= field->coords.x2);
        CHECK(label->x1 >= field->coords.x1 || cursor->x2 >= field->coords.x2 - 2);
    }
    TAP_CANCEL();
    wait(500);
}

/* Without anything black, unlike the real screens */
static void create_nothing(lv_obj_t * screen) { (void)screen; }

static const ui_screen_t EMPTY = { .name = "Empty", .create = create_nothing };

/* The pictures of the last slide. They stay in memory after it */
static const lv_img_dsc_t * s_pictures[2];

static void find_pictures(void)
{
    ui_open(&EMPTY);  /* The stage with the pictures is LVGL's active screen while they slide */
    for(int i = 0; i < 2; i++) s_pictures[i] = lv_img_get_src(lv_obj_get_child(lv_scr_act(), i));
    wait(500);
    ui_open_now(&ui_WelcomeScreen);
}

static int count_pixels(const lv_img_dsc_t * picture, const lv_area_t * area, lv_color_t color)
{
    const lv_color_t * pixels = (const lv_color_t *)picture->data;
    int count = 0;
    for(int y = area->y1; y <= area->y2; y++) {
        for(int x = area->x1; x <= area->x2; x++) count += pixels[y * W + x].full == color.full;
    }
    return count;
}

/* Text and the key preview are black. Nothing else in these places is */
static void check_no_picture_has_the_password(void)
{
    const lv_area_t field = { 48, 54, 311, 79 }, preview = { 52, 53, 95, 102 };
    for(int i = 0; i < 2; i++) {
        CHECK(count_pixels(s_pictures[i], &field, ui_colors.text) == 0);
        CHECK(count_pixels(s_pictures[i], &preview, ui_colors.text) == 0);
    }
}

static void A_password_is_never_in_the_pictures(void)
{
    const lv_area_t key = { 20, 107, 44, 154 }, field = { 48, 54, 311, 79 };  /* Q */
    find_pictures();

    /* Text that is no secret does slide, which proves that this test looks in the right place */
    open_keyboard("secret", 63, false);
    ui_open(&EMPTY);
    CHECK(count_pixels(s_pictures[0], &key, ui_colors.key) > 100);
    CHECK(count_pixels(s_pictures[0], &field, ui_colors.text) > 100);
    wait(500);
    ui_open_now(&ui_WelcomeScreen);

    for(int way = 0; way < 6; way++) {
        ui_KeyboardScreen_open(&(ui_keyboard_t){ .text = "secret", .password = true });
        check_no_picture_has_the_password();  /* Sliding in */
        wait(500);
        TAP_SHOW();
        CHECK(strcmp(shown_text(), "secret") == 0);
        if(way == 0) TAP_CANCEL();
        if(way == 1) swipe(180, 70, 180, 5);
        if(way == 2) TAP_RETURN();
        if(way == 3) ui_open(&ui_QuickSettingsScreen);  /* Another overlay, such as a message */
        if(way == 4) ui_open(&EMPTY);          /* Such as when an alarm rings */
        if(way == 5) {
            s_finger.point.x = 32;  /* The same, while Q is pressed */
            s_finger.point.y = 130;
            s_finger.state = LV_INDEV_STATE_PRESSED;
            wait(100);
            ui_open(&EMPTY);
            CHECK(count_pixels(s_pictures[0], &key, ui_colors.key) < 100);
        }
        CHECK(!ui_is_open(&ui_KeyboardScreen));
        check_no_picture_has_the_password();
        wait(500);
        s_finger.state = LV_INDEV_STATE_RELEASED;
        wait(50);
        check_no_picture_has_the_password();
        ui_open_now(&ui_WelcomeScreen);
    }
}

static void Closing_the_keyboard_cancels_and_wipes(void)
{
    for(int way = 0; way < 4; way++) {
        open_keyboard(NULL, 63, true);
        TAP_SHOW();
        type("secret");
        const char * text = shown_text();  /* The keyboard's own memory, not a copy */
        CHECK(strcmp(text, "secret") == 0);
        if(way == 0) TAP_CANCEL();
        if(way == 1) swipe(180, 70, 180, 5);
        if(way == 2) ui_open(&ui_ClockScreen);  /* Such as when an alarm rings */
        if(way == 3) TAP_RETURN();
        wait(500);
        CHECK(!ui_is_open(&ui_KeyboardScreen) && s_confirmed == (way == 3));
        for(int i = 0; i < 6; i++) CHECK(text[i] == '\0');
        ui_open_now(&ui_WelcomeScreen);
    }
    open_keyboard(NULL, 63, false);
    CHECK(shown_text()[0] == '\0');
    TAP_CANCEL();
    wait(500);
}

static void Keyboard_deletes(void)
{
    open_keyboard("abcdefghijkl", 63, false);
    TAP_DELETE();
    CHECK(strcmp(shown_text(), "abcdefghijk") == 0);
    s_finger.state = LV_INDEV_STATE_PRESSED;  /* Hold it */
    wait(700);
    s_finger.state = LV_INDEV_STATE_RELEASED;
    wait(50);
    CHECK(strlen(shown_text()) < 10 && strlen(shown_text()) > 3);
    for(int i = 0; i < 15; i++) TAP_DELETE();
    CHECK(shown_text()[0] == '\0');
    TAP_RETURN();
    CHECK(s_confirmed == 1 && s_typed[0] == '\0');
}

static void Keyboard_shift(void)
{
    open_keyboard(NULL, 63, false);  /* Starts with a capital, unlike a password */
    tap(32, 130);
    tap(32, 130);
    TAP_SHIFT();
    tap(32, 130);
    tap(32, 130);
    TAP_SHIFT();
    TAP_SHIFT();  /* Locks */
    tap(32, 130);
    tap(32, 130);
    TAP_SHIFT();
    tap(32, 130);
    TAP_SHIFT();
    wait(500);
    TAP_SHIFT();  /* Too late to lock */
    tap(32, 130);
    TAP_RETURN();
    CHECK(strcmp(s_typed, "QqQqQQqq") == 0);
}

static void Keys_reach_the_round_edge(void)
{
    open_keyboard(NULL, 63, true);
    tap(22, 105);
    tap(338, 105);
    tap(3, 185);
    tap(356, 185);
    tap(85, 330);   /* 123 */
    tap(22, 130);
    tap(20, 260);   /* #+= */
    tap(338, 130);
    tap(340, 260);  /* Delete */
    tap(338, 130);
    tap(105, 340);  /* ABC */
    tap(183, 355);  /* Space */
    CHECK(ui_is_open(&ui_KeyboardScreen));
    tap(275, 330);  /* Return */
    wait(500);
    CHECK(s_confirmed == 1 && strcmp(s_typed, "qpal1= ") == 0);
}

static void Sliding_over_keys_changes_the_key(void)
{
    open_keyboard(NULL, 63, true);
    swipe(32, 130, 63, 130);     /* Q to W */
    swipe(32, 130, 40, 132);     /* The finger only rolled */
    swipe(316, 130, 316, 20);    /* Off the keyboard, so nothing is typed */
    swipe(40, 190, 300, 190);    /* Would be a swipe elsewhere. A to L */
    swipe(48, 190, 48, 330);     /* A to 123 */
    CHECK(ui_is_open(&ui_KeyboardScreen) && !ui_is_open(&ui_QuickSettingsScreen));
    CHECK(find_key('5') != NULL);
    TAP_RETURN();
    CHECK(strcmp(s_typed, "wql") == 0);
}

static void on_too_short(const char * text)
{
    s_confirmed++;
    ui_KeyboardScreen_open(&(ui_keyboard_t){ .prompt = "Too short", .text = text, .confirmed = on_confirmed });
}

static void Keyboard_can_open_again_when_it_closes(void)
{
    s_confirmed = 0;
    ui_KeyboardScreen_open(&(ui_keyboard_t){ .prompt = "Password", .password = true, .confirmed = on_too_short });
    wait(500);
    type("abc");
    TAP_RETURN();
    CHECK(ui_is_open(&ui_KeyboardScreen) && strcmp(shown_text(), "abc") == 0);
    type("d");
    TAP_RETURN();
    CHECK(s_confirmed == 2 && strcmp(s_typed, "abcd") == 0 && !ui_is_open(&ui_KeyboardScreen));
}

static void Typing_test_screen(void)
{
    ui_open_now(&ui_KeyboardTestScreen);
    for(int i = 0; i < 4; i++) {
        tap(180, 250);
        wait(500);
        type(i == 1 ? "Blue" : "Blue7!kite_42#mQ");
        TAP_RETURN();
        const char * results = lv_label_get_text(lv_obj_get_child(lv_scr_act(), 4));
        if(i == 2) CHECK(strstr(results, "1: right") && strstr(results, "\n2: wrong") && strstr(results, "\n3: right"));
        if(i == 3) CHECK(strstr(results, "1: right") == results && !strstr(results, "2:"));
    }
    ui_open_now(&ui_WelcomeScreen);
}

static bool open_and_close(int times, const ui_screen_t * extra)
{
    int32_t blocks, bytes;
    const bool passed = ui_test_open_close(times, extra, wait, &blocks, &bytes);
    printf("  %s: %d blocks never freed, %d bytes less free. %s\n", extra ? extra->name : "All screens",
           (int)blocks, (int)bytes, passed ? "No leak" : "Leaks");
    return passed;
}

static void Opening_and_closing_200_times_loses_no_memory(void)
{
    CHECK(open_and_close(200, NULL));
    for(int i = 0; i < UI_CURVED_TITLE_TEST_COUNT; i++) CHECK(open_and_close(200, &ui_CurvedTitleTestScreens[i]));
    CHECK(ui_CurvedTitle_drawings == 0);
}

/* Like a new screen would be. It doesn't leak, but leaves the free memory in more pieces */
static lv_timer_t * s_timer;

static void on_timer(lv_timer_t * timer) { (void)timer; }

static void create_new_screen(lv_obj_t * screen)
{
    lv_label_set_text(lv_label_create(screen), "A new screen");
    lv_obj_t * button = lv_btn_create(screen);
    lv_obj_center(button);
    lv_label_set_text(lv_label_create(button), "Press");
    lv_obj_align(lv_slider_create(screen), LV_ALIGN_CENTER, 0, 60);
    s_timer = lv_timer_create(on_timer, 1000, NULL);
}

static void destroy_new_screen(void) { lv_timer_del(s_timer); }

static const ui_screen_t NEW_SCREEN = { .name = "New screen", .create = create_new_screen, .destroy = destroy_new_screen };

static int s_opened;

static void leak_one_object(lv_obj_t * screen)
{
    (void)screen;
    if(++s_opened == 5) lv_obj_create(lv_layer_sys());
}

static void leak_timers(lv_obj_t * screen)
{
    (void)screen;
    lv_timer_create(on_timer, 1000, NULL);
}

static void leak_styles(lv_obj_t * screen)
{
    lv_style_t style;
    lv_style_init(&style);
    lv_style_set_text_color(&style, lv_color_black());
    lv_style_set_bg_color(&style, lv_color_black());
    (void)screen;
}

/* The number of blocks stays the same: LVGL keeps the callbacks in one block, which grows */
static void leak_callbacks(lv_obj_t * screen)
{
    (void)screen;
    lv_obj_add_event_cb(lv_layer_sys(), on_draw, LV_EVENT_PRESSED, NULL);
}

static void Only_leaks_count_as_leaks(void)
{
    static const ui_screen_t object = { .name = "One leaked object", .create = leak_one_object };
    static const ui_screen_t timers = { .name = "Leaked timers", .create = leak_timers };
    static const ui_screen_t styles = { .name = "Leaked styles", .create = leak_styles };
    static const ui_screen_t callbacks = { .name = "Leaked callbacks", .create = leak_callbacks };
    CHECK(open_and_close(200, &NEW_SCREEN));
    CHECK(!open_and_close(200, &object));
    CHECK(!open_and_close(200, &timers));
    CHECK(!open_and_close(200, &styles));
    CHECK(!open_and_close(40, &callbacks));  /* LVGL allows 63 on one object */
}

static void Only_one_screen_and_overlay_ever_existed(void)
{
    CHECK(s_most_screens == 1);
    CHECK(s_most_overlays == 1);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    lv_init();
    static lv_disp_draw_buf_t draw_buf;
    static lv_disp_drv_t disp;
    lv_disp_draw_buf_init(&draw_buf, s_buf1, s_buf2, W * H / 10);
    lv_disp_drv_init(&disp);
    disp.hor_res = W;
    disp.ver_res = H;
    disp.flush_cb = flush;
    disp.draw_buf = &draw_buf;
    lv_disp_drv_register(&disp);
    static lv_indev_drv_t indev;
    lv_indev_drv_init(&indev);
    indev.type = LV_INDEV_TYPE_POINTER;
    indev.read_cb = read_finger;
    lv_indev_drv_register(&indev);

    ui_init();
    wait(100);

#define RUN(test) (printf("%s\n", #test), test())
    RUN(The_overlay_slides_over_the_screen);
    RUN(Swiping_between_screens);
    RUN(Swiping_down_opens_the_overlay_from_any_screen);
    RUN(A_scrolling_list_still_scrolls);
    RUN(Swiping_presses_nothing_but_tapping_does);
    RUN(Back_returns_the_way_you_came);
    RUN(Opening_during_a_slide);
    RUN(A_slide_shows_both_screens_as_they_are);
    RUN(A_see_through_overlay_can_open_a_screen);
    RUN(Touches_at_the_top_are_forgotten_when_they_end);
    RUN(Pulling_down_from_above_a_list);
    RUN(An_overlay_that_opens_during_a_touch_stays);
    RUN(Dragging_a_widget_that_opted_out_is_not_a_swipe);
    RUN(Keyboard_types_every_password_character);
    RUN(Keyboard_stops_at_the_maximum_length);
    RUN(Keyboard_hides_and_shows_a_password);
    RUN(Keyboard_shows_the_end_of_long_text);
    RUN(Closing_the_keyboard_cancels_and_wipes);
    RUN(A_password_is_never_in_the_pictures);
    RUN(Keyboard_deletes);
    RUN(Keyboard_shift);
    RUN(Keys_reach_the_round_edge);
    RUN(Sliding_over_keys_changes_the_key);
    RUN(Keyboard_can_open_again_when_it_closes);
    RUN(Typing_test_screen);
    RUN(Setters_and_names);
    RUN(Fonts_have_accented_letters);
    RUN(Images_are_not_copied);
    RUN(Curved_title_is_in_the_picture_and_follows_the_theme);
    RUN(Curved_title_is_not_drawn_again_while_nothing_changes);
    RUN(Curved_title_without_memory_is_straight);
    RUN(Curved_title_reports_a_missing_letter);
    RUN(Opening_and_closing_200_times_loses_no_memory);
    RUN(Only_one_screen_and_overlay_ever_existed);
    RUN(Only_leaks_count_as_leaks);  /* Last, because it leaks */

    lv_mem_monitor_t heap;
    lv_mem_monitor(&heap);
    printf("LVGL heap peak %.1f of %.0f KB\n", heap.max_used / 1024.0, heap.total_size / 1024.0);
    printf(s_failures ? "%d checks FAILED\n" : "All passed\n", s_failures);
    return s_failures ? 1 : 0;
}
