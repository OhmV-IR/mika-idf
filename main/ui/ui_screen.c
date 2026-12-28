#include "ui_screen.h"

#include <stdlib.h>
#include <string.h>

#include "ui_bench.h"
#include "ui_events.h"
#include "ui_theme.h"

#define SLIDE_MS       250
#define FADE_MS        600
#define TOP_EDGE       50   /* px. A pull down that starts here opens the overlay, even over a scrolling list */
#define PULL_DISTANCE  50   /* px */
#define HISTORY_LENGTH 16

typedef struct {
    const ui_screen_t * type;  /* NULL when nothing is open */
    lv_obj_t * root;
} slot_t;

static slot_t s_screen, s_overlay, s_message, s_screensaver, s_ringing;
static const ui_screen_t * s_swipe_down;

static const ui_screen_t * s_history[HISTORY_LENGTH];  /* The screens ui_back() returns to, newest last */
static int s_history_count;

/* ---- Sliding ----
 * Two screens must not exist at once, so what slides is a picture of each. Drawing two pictures also takes the same
 * short time for every screen. While they slide, the stage is LVGL's active screen and ignores touches.
 * SLIDE_FADE moves nothing: picture 1 appears over picture 0. */
typedef enum { SLIDE_FORWARD, SLIDE_BACK, SLIDE_OVERLAY_IN, SLIDE_OVERLAY_OUT, SLIDE_FADE } slide_t;

/* Where each picture starts and ends, counted in screens. Picture 1 is on top. */
static const struct {
    struct { int8_t x0, y0, x1, y1; } picture[2];
} SLIDES[] = {
    [SLIDE_FORWARD]     = {{{0, 0, -1, 0}, {1, 0, 0, 0}}},
    [SLIDE_BACK]        = {{{0, 0, 1, 0}, {-1, 0, 0, 0}}},
    [SLIDE_OVERLAY_IN]  = {{{0, 0, 0, 0}, {0, -1, 0, 0}}},
    [SLIDE_OVERLAY_OUT] = {{{0, 0, 0, 0}, {0, 0, 0, -1}}},
    [SLIDE_FADE]        = {{{0, 0, 0, 0}, {0, 0, 0, 0}}},
};

static lv_obj_t * s_stage;
static lv_color_t * s_pixels[2];  /* The pictures */
static lv_area_t s_place[2];      /* Where they are now */
static lv_opa_t s_opa;            /* Of picture 1 */
static uint32_t s_pixels_size;
static slide_t s_slide;
static bool s_sliding;

#if defined(UI_SIM) || CONFIG_UI_SCREENSHOT
static void (*s_on_picture)(bool starts);
static void (*s_on_slide)(bool starts);

void ui_screen_watch(void (*picture)(bool starts), void (*slide)(bool starts))
{
    s_on_picture = picture;
    s_on_slide = slide;
}

const lv_color_t * ui_screen_picture(int i) { return s_pixels[i]; }

static void tell_picture(bool starts) { if(s_on_picture) s_on_picture(starts); }
static void tell_slide(bool starts) { if(s_on_slide) s_on_slide(starts); }
#else
static inline void tell_picture(bool starts) { LV_UNUSED(starts); }
static inline void tell_slide(bool starts) { LV_UNUSED(starts); }
#endif

/* Draws obj, which has the size of the screen, into pixels. The same as lv_snapshot_take_to_buf, but that sets every
 * pixel through a callback, which takes a third longer than LVGL's normal drawing. */
static bool draw_into(lv_color_t * pixels, lv_obj_t * obj)
{
    lv_area_t area;
    lv_obj_update_layout(obj);
    lv_obj_get_coords(obj, &area);
    if(lv_area_get_size(&area) * sizeof(lv_color_t) != s_pixels_size) return false;

    const lv_disp_drv_t * screen = lv_obj_get_disp(obj)->driver;
    lv_draw_ctx_t * ctx = lv_mem_alloc(screen->draw_ctx_size);
    if(!ctx) return false;

    /* A display that exists only while drawing, and whose memory is the picture */
    lv_disp_drv_t driver;
    lv_disp_drv_init(&driver);
    driver.hor_res = LV_HOR_RES;
    driver.ver_res = LV_VER_RES;
    driver.draw_ctx = ctx;
    lv_disp_t disp;
    lv_memset_00(&disp, sizeof(disp));
    disp.driver = &driver;
    screen->draw_ctx_init(&driver, ctx);
    ctx->buf = pixels;
    ctx->buf_area = &area;
    ctx->clip_area = &area;

    lv_disp_t * before = _lv_refr_get_disp_refreshing();
    _lv_refr_set_disp_refreshing(&disp);
    lv_obj_redraw(ctx, obj);
    _lv_refr_set_disp_refreshing(before);

    screen->draw_ctx_deinit(&driver, ctx);
    lv_mem_free(ctx);
    return true;
}

/* False if the slide must be skipped. Something see-through can't be slid, because a picture has no transparency. */
static bool take_picture(int i, lv_obj_t * obj)
{
    if(!s_pixels[i] || lv_obj_get_style_bg_opa(obj, LV_PART_MAIN) < LV_OPA_COVER) return false;
    tell_picture(true);
    const bool drawn = draw_into(s_pixels[i], obj);
    tell_picture(false);
    return drawn;
}

/* Draws the part of the pictures that LVGL asks for. They are not lv_img objects, because LVGL draws the screen in
 * ten parts, and finding out again for each part how to draw two images took longer than copying their pixels. */
static void draw_pictures(lv_event_t * e)
{
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);
    lv_draw_img_dsc_t dsc;
    lv_draw_img_dsc_init(&dsc);
    const bool only_top = s_opa == LV_OPA_COVER && _lv_area_is_in(ctx->clip_area, &s_place[1], 0);
    for(int i = only_top ? 1 : 0; i < 2; i++) {
        if(i == 1) dsc.opa = s_opa;
        lv_draw_img_decoded(ctx, &dsc, &s_place[i], (const uint8_t *)s_pixels[i], LV_IMG_CF_TRUE_COLOR);
    }
}

static void slide_to(void * var, int32_t progress)
{
    LV_UNUSED(var);
    const int32_t w = LV_HOR_RES, h = LV_VER_RES, end = LV_HOR_RES;
    progress &= ~1;  /* An odd number of pixels to the side makes LVGL copy the picture byte by byte, which is slow */
    for(int i = 0; i < 2; i++) {
        const int32_t x0 = SLIDES[s_slide].picture[i].x0 * w, x1 = SLIDES[s_slide].picture[i].x1 * w;
        const int32_t y0 = SLIDES[s_slide].picture[i].y0 * h, y1 = SLIDES[s_slide].picture[i].y1 * h;
        const lv_coord_t x = (lv_coord_t)(x0 + (x1 - x0) * progress / end), y = (lv_coord_t)(y0 + (y1 - y0) * progress / end);
        if(x == s_place[i].x1 && y == s_place[i].y1) continue;
        lv_obj_invalidate_area(s_stage, &s_place[i]);
        lv_area_set(&s_place[i], x, y, (lv_coord_t)(x + w - 1), (lv_coord_t)(y + h - 1));
        lv_obj_invalidate_area(s_stage, &s_place[i]);
    }

    const lv_opa_t opa = s_slide == SLIDE_FADE ? (lv_opa_t)(progress * LV_OPA_COVER / end) : LV_OPA_COVER;
    if(opa != s_opa) lv_obj_invalidate(s_stage);
    s_opa = opa;
}

static void end_slide(void)
{
    if(s_sliding) tell_slide(false);
    if(s_sliding && s_slide == SLIDE_FADE) ui_ignore_touch();  /* One that began on the picture of the old screen */
    s_sliding = false;
    if(s_overlay.root) lv_obj_clear_flag(s_overlay.root, LV_OBJ_FLAG_HIDDEN);
    lv_scr_load(s_screen.root);
}

static void on_slide_ready(lv_anim_t * a)
{
    LV_UNUSED(a);
    end_slide();
}

static void start_slide(slide_t slide)
{
    tell_slide(true);
    s_sliding = true;
    s_slide = slide;
    slide_to(NULL, 0);
    if(s_overlay.root) lv_obj_add_flag(s_overlay.root, LV_OBJ_FLAG_HIDDEN);
    lv_scr_load(s_stage);

    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &s_slide);
    lv_anim_set_exec_cb(&a, slide_to);
    lv_anim_set_values(&a, 0, LV_HOR_RES);
    lv_anim_set_time(&a, slide == SLIDE_FADE ? FADE_MS : SLIDE_MS);
    lv_anim_set_path_cb(&a, slide == SLIDE_FADE ? lv_anim_path_linear : lv_anim_path_ease_out);
    lv_anim_set_ready_cb(&a, on_slide_ready);
    lv_anim_start(&a);
}

static void finish_slide(void)
{
    if(!s_sliding) return;
    lv_anim_del(&s_slide, slide_to);
    end_slide();
}

/* ---- Creating and deleting ---- */
static void on_gesture(lv_event_t * e);

static void create(slot_t * slot, const ui_screen_t * type, lv_obj_t * parent)
{
    lv_obj_t * root = lv_obj_create(parent);
    lv_obj_remove_style_all(root);
    lv_obj_add_style(root, &ui_style_screen, LV_PART_MAIN);
    if(parent) lv_obj_set_size(root, LV_HOR_RES, LV_VER_RES);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_flag(root, LV_OBJ_FLAG_PRESS_LOCK);  /* As widgets have, so a touch sends PRESSED once. See on_touch */
    lv_obj_add_event_cb(root, on_gesture, LV_EVENT_GESTURE, slot);

    slot->type = type;
    slot->root = root;
    type->create(root);
    if(parent && s_ringing.root) lv_obj_move_foreground(s_ringing.root);  /* Nothing opens over it */
    ui_event_opened();
}

static void destroy(slot_t * slot)
{
    if(!slot->root) return;
    const slot_t closing = *slot;
    slot->type = NULL;
    slot->root = NULL;
    if(closing.type->destroy) closing.type->destroy();
#if CONFIG_BENCH
    ui_bench_forget(closing.root);
#endif
    lv_obj_del(closing.root);
}

static void switch_screen(const ui_screen_t * type, slide_t slide, bool animate)
{
    finish_slide();
    animate = animate && s_screen.root && take_picture(0, s_overlay.root ? s_overlay.root : s_screen.root);

    lv_scr_load(s_stage);  /* LVGL must not be left without an active screen */
    destroy(&s_overlay);
    destroy(&s_screen);
    create(&s_screen, type, NULL);

    if(animate && take_picture(1, s_screen.root)) start_slide(slide);
    else end_slide();
}

/* LVGL forgets the pressed widget of a dropped touch, but not the list that it scrolls. That one would glide on for half
 * a second, take the next touch for itself, and LVGL would still move it after it is deleted. Without speed, LVGL ends
 * the scroll as soon as the finger is up, and a list that rests at whole rows still goes to one. */
void ui_drop_touch(void)
{
    for(lv_indev_t * indev = lv_indev_get_next(NULL); indev; indev = lv_indev_get_next(indev)) {
        lv_indev_wait_release(indev);
        indev->proc.types.pointer.scroll_throw_vect = (lv_point_t){0, 0};
    }
}

/* What changes below the ringing screen appears under no finger, and a press on its Stop or Snooze must not be lost */
void ui_ignore_touch(void)
{
    if(!s_ringing.root) ui_drop_touch();
}

static void open_overlay(const ui_screen_t * type, bool animate)
{
    finish_slide();
    if(!s_screen.root || s_overlay.type == type) return;
    ui_ignore_touch();
    destroy(&s_overlay);
    animate = animate && take_picture(0, s_screen.root);
    create(&s_overlay, type, lv_layer_top());
    if(animate && take_picture(1, s_overlay.root)) start_slide(SLIDE_OVERLAY_IN);
}

static void close_overlay(bool animate)
{
    finish_slide();
    if(!s_overlay.root) return;
    animate = animate && take_picture(0, s_screen.root) && take_picture(1, s_overlay.root);
    ui_ignore_touch();
    destroy(&s_overlay);
    if(animate) start_slide(SLIDE_OVERLAY_OUT);
}

/* A message neither slides nor stops a slide below it, so it can come at any moment. */
static void open_message(const ui_screen_t * type)
{
    if(!s_screen.root || s_message.root) return;
    ui_ignore_touch();
    create(&s_message, type, lv_layer_top());
}

void ui_close_message(void)
{
    if(!s_message.root) return;
    ui_ignore_touch();
    destroy(&s_message);
}

/* Nothing below it is touched, so that all of it is there again afterwards, such as how far a list was scrolled */
static void open_screensaver(const ui_screen_t * type)
{
    if(!s_screen.root || s_screensaver.root) return;
    ui_ignore_touch();
    create(&s_screensaver, type, lv_layer_top());
    if(s_message.root) lv_obj_move_to_index(s_screensaver.root, (int32_t)lv_obj_get_index(s_message.root));
}

void ui_close_screensaver(void)
{
    if(!s_screensaver.root) return;
    ui_ignore_touch();
    destroy(&s_screensaver);
}

/* As the screensaver, it touches nothing below it. create() keeps it above all that opens later */
static void open_ringing(const ui_screen_t * type)
{
    if(!s_screen.root || s_ringing.root) return;
    ui_drop_touch();
    create(&s_ringing, type, lv_layer_top());
}

void ui_close_ringing(void)
{
    if(!s_ringing.root) return;
    ui_drop_touch();
    destroy(&s_ringing);
}

/* ---- Opening and going back ---- */
static void open(const ui_screen_t * type, bool animate)
{
    const ui_screen_t * const other = type->instead ? type->instead() : NULL;
    if(other) type = other;
    if(type->ringing) {
        open_ringing(type);
        return;
    }
    if(type->screensaver) {
        open_screensaver(type);
        return;
    }
    if(type->message) {
        open_message(type);
        return;
    }
    if(type->overlay) {
        open_overlay(type, animate);
        return;
    }
    if(type == s_screen.type) {
        close_overlay(animate);
        return;
    }
    for(int i = 0; i < s_history_count; i++) {
        if(s_history[i] == type) {
            s_history_count = i;
            switch_screen(type, SLIDE_BACK, animate);
            return;
        }
    }
    if(s_screen.type) {
        if(s_history_count == HISTORY_LENGTH) {
            memmove(&s_history[0], &s_history[1], sizeof(s_history) - sizeof(s_history[0]));
            s_history_count--;
        }
        s_history[s_history_count++] = s_screen.type;
    }
    switch_screen(type, SLIDE_FORWARD, animate);
}

void ui_open(const ui_screen_t * screen)
{
    open(screen, true);
}

void ui_open_now(const ui_screen_t * screen)
{
    open(screen, false);
}

void ui_open_over(const ui_screen_t * screen, const ui_screen_t * below)
{
    if(!s_screen.root) return;
    s_history[0] = below;
    s_history_count = 1;
    switch_screen(screen, SLIDE_FORWARD, true);
}

void ui_replace(const ui_screen_t * screen)
{
    if(!s_screen.root) return;
    for(int i = 0; i < s_history_count; i++) {
        if(s_history[i] == screen) s_history_count = i;
    }
    ui_ignore_touch();  /* This is not always the answer to a tap, so a finger may rest on the glass */
    switch_screen(screen, SLIDE_FADE, true);
}

void ui_forget(const ui_screen_t * screen)
{
    int kept = 0;
    for(int i = 0; i < s_history_count; i++) {
        if(s_history[i] != screen) s_history[kept++] = s_history[i];
    }
    s_history_count = kept;
}

void ui_back(void)
{
    if(s_overlay.root) close_overlay(true);
    else if(s_history_count > 0) open(s_history[s_history_count - 1], true);
}

void ui_screen_forget_history(void)
{
    s_history_count = 0;
}

bool ui_has_overlay(void)
{
    return s_overlay.root != NULL;
}

bool ui_is_covered(void)
{
    return s_overlay.root || s_message.root || s_screensaver.root || s_ringing.root;
}

bool ui_is_open(const ui_screen_t * screen)
{
    return screen == s_screen.type || screen == s_overlay.type || screen == s_message.type ||
           screen == s_screensaver.type || screen == s_ringing.type;
}

#if CONFIG_BENCH
void ui_bench_open(const char * names[4])
{
    const slot_t * const slots[] = {&s_screen, &s_overlay, &s_message, &s_ringing};
    for(int i = 0; i < 4; i++) names[i] = slots[i]->type ? slots[i]->type->name : NULL;
}
#endif

/* ---- Swipes ---- */
static void on_gesture(lv_event_t * e)
{
    const slot_t * slot = lv_event_get_user_data(e);
    const lv_dir_t direction = lv_indev_get_gesture_dir(lv_indev_get_act());
    lv_indev_wait_release(lv_indev_get_act());  /* Or letting go would press whatever is under the finger */
    if(slot == &s_screen && s_overlay.root) return;  /* An overlay opened by itself during the touch */
    if(slot == &s_screensaver || slot == &s_ringing) return;  /* A swipe on them does not act on what they cover */

    if(slot == &s_screen && direction == LV_DIR_BOTTOM) {
        ui_open(s_swipe_down);
        return;
    }
    if(slot->type->swipe && slot->type->swipe(direction)) return;
    if(direction == (slot == &s_overlay ? LV_DIR_TOP : LV_DIR_RIGHT)) ui_back();
}

/* The object LVGL sends the gestures of this touch to: the screen, or a widget that keeps drags for itself */
static lv_obj_t * gesture_target(void)
{
    lv_obj_t * obj = lv_indev_get_obj_act();
    while(obj && lv_obj_has_flag(obj, LV_OBJ_FLAG_GESTURE_BUBBLE)) obj = lv_obj_get_parent(obj);
    return obj;
}

/* LVGL sends no gesture while a list scrolls, so follow pulls from the top edge here. Runs for every touch event.
 * Not every touch ends with an event, so everything remembered about one is set again when the next starts. */
static void on_touch(lv_indev_drv_t * driver, uint8_t code)
{
    LV_UNUSED(driver);
    static bool pulling;
    static lv_point_t start;
    lv_point_t now;
    lv_indev_get_point(lv_indev_get_act(), &now);

    if(code == LV_EVENT_PRESSED) {
        start = now;
        pulling = now.y < TOP_EDGE && s_screen.root && gesture_target() == s_screen.root;
    }
    else if(code == LV_EVENT_PRESSING && pulling && now.y - start.y > PULL_DISTANCE) {
        pulling = false;
        if(s_overlay.root || LV_ABS(now.x - start.x) > now.y - start.y) return;
        lv_indev_wait_release(lv_indev_get_act());
        ui_open(s_swipe_down);
    }
}

void ui_screen_init(const ui_screen_t * swipe_down)
{
    s_swipe_down = swipe_down;

    s_stage = lv_scr_act();  /* The empty screen LVGL starts with */
    /* The pictures always cover the whole stage, so don't spend time on filling what is behind them */
    lv_obj_remove_style_all(s_stage);
    lv_disp_set_bg_opa(NULL, LV_OPA_TRANSP);
    lv_obj_clear_flag(s_stage, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_stage, draw_pictures, LV_EVENT_DRAW_MAIN, NULL);

    /* 253 KB each. The device puts blocks this big in PSRAM. Without them screens still open, but don't slide */
    s_pixels_size = LV_HOR_RES * LV_VER_RES * sizeof(lv_color_t);
    for(int i = 0; i < 2; i++) {
        s_pixels[i] = malloc(s_pixels_size);
        lv_area_set(&s_place[i], 0, 0, LV_HOR_RES - 1, LV_VER_RES - 1);
    }

    for(lv_indev_t * indev = lv_indev_get_next(NULL); indev; indev = lv_indev_get_next(indev)) {
        indev->driver->feedback_cb = on_touch;
    }
}
