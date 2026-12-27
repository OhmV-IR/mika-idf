#include "ui_Spiral.h"

#include <math.h>
#include <stdlib.h>

#include "../ui_theme.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

/* The path in Figma is this within 0.03 px: x = MIDDLE_X + GROW_X * angle * cos(angle), and y with the sine */
#define MIDDLE_X     163.816f
#define MIDDLE_Y     193.992f
#define GROW_X       10.4078f  /* px per radian */
#define GROW_Y       11.0784f
#define HALF_LINE    5.625f    /* px. Half as wide as the line */

/* The size of the picture, which is as large as the screen, and the Figma layer. That leaves out half of the line's width */
#define SIZE         360
#define LAYER_TOP    2
#define LAYER_HEIGHT 349

/* How a finger may trace it. The turns are 65 px or more apart, so 40 px beside the line can be nearer to another turn.
 * That does no harm, because only the next AHEAD px of the line count */
#define BESIDE       40.0f     /* px, which is about 5 mm */
#define AHEAD        60.0f     /* px. A finger is read every 30 ms, so this allows 2 m of line in a second */
#define STEP         2.0f      /* px. How precisely to look for the nearest place */

/* Each pixel of the picture says how much of it the line covers, and from which angle on it is filled. Angle 0 is only
 * for the round start of the filled part, which the pale line does not have. */
#define COVER_BITS   4
#define COVER_MAX    ((1 << COVER_BITS) - 1)
#define ANGLE_UNITS  ((float)(UINT16_MAX >> COVER_BITS) / UI_SPIRAL_END)

typedef struct {
    lv_obj_t obj;
    uint16_t * pixels;
    float angle;               /* How far it is filled. Below 0: not at all */
    lv_opa_t paleness;
} spiral_t;

static void on_create(const lv_obj_class_t * class_p, lv_obj_t * obj);
static void on_delete(const lv_obj_class_t * class_p, lv_obj_t * obj);
static void on_event(const lv_obj_class_t * class_p, lv_event_t * e);

static const lv_obj_class_t CLASS = {
    .base_class = &lv_obj_class,
    .constructor_cb = on_create,
    .destructor_cb = on_delete,
    .event_cb = on_event,
    .instance_size = sizeof(spiral_t),
};

#ifdef UI_SIM
bool ui_Spiral_no_memory;
int ui_Spiral_drawings;
#endif

/* ---- The path ---- */

void ui_Spiral_point(float angle, float * x, float * y)
{
    *x = MIDDLE_X + GROW_X * angle * cosf(angle);
    *y = MIDDLE_Y + GROW_Y * angle * sinf(angle);
}

float ui_Spiral_ahead(float angle, float distance)
{
    const float dx = GROW_X * (cosf(angle) - angle * sinf(angle)), dy = GROW_Y * (sinf(angle) + angle * cosf(angle));
    return LV_MIN(angle + distance / hypotf(dx, dy), UI_SPIRAL_END);
}

float ui_Spiral_follow(float angle, float x, float y)
{
    float nearest = BESIDE, found = angle;
    for(float ahead = 0; ahead <= AHEAD && angle < UI_SPIRAL_END; ahead += STEP) {
        float line_x, line_y;
        ui_Spiral_point(angle, &line_x, &line_y);
        const float distance = hypotf(x - line_x, y - line_y);
        if(distance < nearest) {
            nearest = distance;
            found = angle;
        }
        angle = ui_Spiral_ahead(angle, STEP);
    }
    return found;
}

/* ---- The picture ---- */

/* The pixels that a short piece of the line touches, on the screen */
static lv_area_t piece_area(float x0, float y0, float x1, float y1)
{
    const float around = HALF_LINE + 1;
    return (lv_area_t){
        .x1 = (lv_coord_t)LV_MAX(floorf(fminf(x0, x1) - around), 0),
        .y1 = (lv_coord_t)LV_MAX(floorf(fminf(y0, y1) - around), 0),
        .x2 = (lv_coord_t)LV_MIN(ceilf(fmaxf(x0, x1) + around), SIZE - 1),
        .y2 = (lv_coord_t)LV_MIN(ceilf(fmaxf(y0, y1) + around), SIZE - 1),
    };
}

/* A straight piece with round ends. Where pieces overlap, each pixel keeps the one that covers most of it, or the first */
static void draw_piece(uint16_t * pixels, float from, float to)
{
    float x0, y0, x1, y1;
    ui_Spiral_point(from, &x0, &y0);
    ui_Spiral_point(to, &x1, &y1);
    const float dx = x1 - x0, dy = y1 - y0, square = dx * dx + dy * dy;
    const lv_area_t area = piece_area(x0, y0, x1, y1);
    /* Pixels this far from the middle of the line are all in it, or all out of it */
    const float inside = HALF_LINE - 0.5f, outside = HALF_LINE + 0.5f;
    for(int y = area.y1; y <= area.y2; y++) {
        uint16_t * pixel = &pixels[y * SIZE + area.x1];
        for(int x = area.x1; x <= area.x2; x++, pixel++) {
            const float px = (float)x + 0.5f - x0, py = (float)y + 0.5f - y0;
            const float along = (px * dx + py * dy) / square, part = LV_CLAMP(0, along, 1);
            const float beside_x = px - part * dx, beside_y = py - part * dy;
            const float distance = beside_x * beside_x + beside_y * beside_y;  /* Its square, which is faster */
            if(distance >= outside * outside) continue;
            const float cover = distance <= inside * inside ? 1 : outside - sqrtf(distance);
            const uint16_t covered = (uint16_t)lroundf(cover * COVER_MAX);
            if(covered <= (*pixel & COVER_MAX)) continue;
            const uint16_t angle = (uint16_t)((from + part * (to - from)) * ANGLE_UNITS);
            const bool before_start = from == 0 && along < 0;
            *pixel = (uint16_t)((before_start ? 0 : LV_MAX(angle, 1)) << COVER_BITS | covered);
        }
    }
}

static uint16_t * draw_picture(void)
{
    const size_t size = SIZE * SIZE * sizeof(uint16_t);
#ifdef ESP_PLATFORM
    uint16_t * pixels = heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM);
#else
    uint16_t * pixels = ui_Spiral_no_memory ? NULL : calloc(1, size);
    if(pixels) ui_Spiral_drawings++;
#endif
    if(!pixels) return NULL;
    for(float angle = 0; angle < UI_SPIRAL_END;) {
        /* Shorter where it bends more. The straight pieces are then nowhere more than 0.1 px beside the path */
        const float next = ui_Spiral_ahead(angle, LV_CLAMP(1, angle, 6));
        draw_piece(pixels, angle, next);
        angle = next;
    }
    return pixels;
}

static void on_create(const lv_obj_class_t * class_p, lv_obj_t * obj)
{
    LV_UNUSED(class_p);
    spiral_t * self = (spiral_t *)obj;
    self->pixels = draw_picture();
    self->angle = -1;
}

static void on_delete(const lv_obj_class_t * class_p, lv_obj_t * obj)
{
    LV_UNUSED(class_p);
    const spiral_t * self = (const spiral_t *)obj;
    if(!self->pixels) return;
    free(self->pixels);
#ifdef UI_SIM
    ui_Spiral_drawings--;
#endif
}

static void draw(const spiral_t * self, lv_draw_ctx_t * ctx)
{
    const lv_coord_t left = self->obj.coords.x1, top = (lv_coord_t)(self->obj.coords.y1 - LAYER_TOP);
    const lv_area_t picture = { left, top, (lv_coord_t)(left + SIZE - 1), (lv_coord_t)(top + SIZE - 1) };
    lv_area_t area;
    if(!self->pixels || !_lv_area_intersect(&area, ctx->clip_area, &picture)) return;

    /* The colour of a pixel that the line covers for so much, in the pale line and in the filled one */
    const lv_color_t done = lv_color_mix(ui_colors.tint, ui_colors.accent_soft, 56);  /* 22% */
    const lv_color_t line = lv_color_mix(done, ui_colors.text_blue, self->paleness);
    lv_color_t pale[COVER_MAX + 1], filled[COVER_MAX + 1];
    for(int i = 0; i <= COVER_MAX; i++) {
        const uint8_t cover = (uint8_t)(i * LV_OPA_COVER / COVER_MAX);
        pale[i] = lv_color_mix(ui_colors.accent_soft, ui_colors.background, cover);
        filled[i] = lv_color_mix(line, ui_colors.background, cover);
    }
    const int up_to = self->angle < 0 ? -1 : (int)(self->angle * ANGLE_UNITS);

    const lv_coord_t width = lv_area_get_width(&area);
    lv_color_t * row = lv_mem_buf_get((uint32_t)width * sizeof(lv_color_t));
    if(!row) return;
    lv_area_t place = area;
    lv_draw_img_dsc_t image;
    lv_draw_img_dsc_init(&image);
    for(lv_coord_t y = area.y1; y <= area.y2; y++) {
        const uint16_t * pixel = &self->pixels[(y - top) * SIZE + area.x1 - left];
        for(int x = 0; x < width; x++) {
            const int cover = pixel[x] & COVER_MAX, angle = pixel[x] >> COVER_BITS;
            row[x] = angle <= up_to ? filled[cover] : angle == 0 ? ui_colors.background : pale[cover];
        }
        place.y1 = place.y2 = y;
        lv_draw_img_decoded(ctx, &image, &place, (const uint8_t *)row, LV_IMG_CF_TRUE_COLOR);
    }
    lv_mem_buf_release(row);
}

static void on_event(const lv_obj_class_t * class_p, lv_event_t * e)
{
    LV_UNUSED(class_p);
    if(lv_obj_event_base(&CLASS, e) != LV_RES_OK) return;
    const lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_DRAW_MAIN) {
        draw((const spiral_t *)lv_event_get_target(e), lv_event_get_draw_ctx(e));
    }
    else if(code == LV_EVENT_REFR_EXT_DRAW_SIZE) {
        lv_event_set_ext_draw_size(e, SIZE - LAYER_HEIGHT - LAYER_TOP);  /* Below the layer, where most is left out */
    }
}

lv_obj_t * ui_Spiral_create(lv_obj_t * parent)
{
    lv_obj_t * obj = lv_obj_class_create_obj(&CLASS, parent);
    lv_obj_class_init_obj(obj);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(obj, 0, LAYER_TOP);
    lv_obj_set_size(obj, SIZE, LAYER_HEIGHT);
    lv_obj_refresh_ext_draw_size(obj);
    return obj;
}

void ui_Spiral_fill(lv_obj_t * spiral, float angle)
{
    spiral_t * self = (spiral_t *)spiral;
    if(angle <= self->angle) return;
    float from = LV_MAX(self->angle, 0);
    self->angle = angle;

    /* In pieces, because the area around a long bend would be large */
    do {
        const float to = LV_MIN(ui_Spiral_ahead(from, 30), angle);
        float x0, y0, x1, y1, x, y;
        ui_Spiral_point(from, &x0, &y0);
        ui_Spiral_point(to, &x1, &y1);
        ui_Spiral_point((from + to) / 2, &x, &y);
        lv_area_t area = piece_area(x0, y0, x, y);
        const lv_area_t rest = piece_area(x, y, x1, y1);
        _lv_area_join(&area, &area, &rest);
        lv_area_move(&area, spiral->coords.x1, (lv_coord_t)(spiral->coords.y1 - LAYER_TOP));
        lv_obj_invalidate_area(spiral, &area);
        from = to;
    } while(from < angle);
}

void ui_Spiral_fade(lv_obj_t * spiral, lv_opa_t paleness)
{
    ((spiral_t *)spiral)->paleness = paleness;
    lv_obj_invalidate(spiral);
}
