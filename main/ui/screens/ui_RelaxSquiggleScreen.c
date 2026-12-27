#include "../ui.h"

#include <math.h>
#include <stdlib.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#define PASS_MS 40000    /* From one end of the line to the other */
#define LENGTH  2033.7f  /* px, of the whole line */
#define STEP    1.5f     /* px. The line is drawn as straight pieces of at most this long */
#define DOT     22       /* px, with the ring around it */

typedef struct { float x, y; } point_t;  /* On the screen */

/* The line, in the direction of the dot, as in Figma: a point, and then two control points and a point for each curve */
static const point_t LINE[] = {
    { 21.48f, 166.63f }, { 20.06f, 169.53f }, { 20.06f, 172.35f }, { 20.54f, 174.97f }, { 21.03f, 177.60f }, { 21.97f, 179.95f },
    { 23.40f, 181.85f }, { 30.54f, 188.51f }, { 37.02f, 200.00f }, { 48.87f, 200.11f }, { 72.33f, 200.33f }, { 83.60f, 200.19f },
    { 92.50f, 194.86f }, { 100.82f, 189.87f }, { 112.47f, 184.84f }, { 123.14f, 180.14f }, { 135.50f, 174.69f }, { 146.88f, 170.91f },
    { 159.24f, 163.26f }, { 175.38f, 153.29f }, { 187.49f, 146.53f }, { 201.99f, 132.60f }, { 220.00f, 115.32f }, { 227.13f, 105.09f },
    { 243.98f, 100.61f }, { 254.67f, 97.77f }, { 270.09f, 97.10f }, { 273.63f, 83.20f }, { 275.04f, 77.65f }, { 276.43f, 68.42f },
    { 274.55f, 63.05f }, { 270.25f, 50.73f }, { 264.30f, 42.29f }, { 256.25f, 36.74f }, { 246.97f, 30.33f }, { 236.45f, 17.68f },
    { 216.10f, 24.42f }, { 203.76f, 28.51f }, { 194.58f, 40.02f }, { 179.08f, 44.61f }, { 166.21f, 48.42f }, { 148.22f, 54.15f },
    { 135.64f, 56.95f }, { 124.93f, 59.34f }, { 113.49f, 60.76f }, { 104.06f, 62.65f }, { 94.56f, 64.55f }, { 82.69f, 64.23f },
    { 74.39f, 71.21f }, { 67.04f, 77.40f }, { 53.59f, 80.47f }, { 52.34f, 91.19f }, { 51.40f, 99.25f }, { 51.94f, 108.88f },
    { 55.68f, 118.23f }, { 59.49f, 127.74f }, { 62.27f, 141.72f }, { 72.08f, 146.24f }, { 82.33f, 150.96f }, { 94.60f, 149.84f },
    { 104.38f, 148.10f }, { 115.07f, 146.20f }, { 127.21f, 135.77f }, { 141.17f, 140.53f }, { 144.01f, 141.50f }, { 145.83f, 143.32f },
    { 146.13f, 146.74f }, { 146.83f, 154.80f }, { 146.96f, 163.80f }, { 141.33f, 168.58f }, { 126.81f, 180.90f }, { 113.15f, 189.71f },
    { 98.12f, 186.08f }, { 92.21f, 184.66f }, { 89.34f, 179.90f }, { 85.08f, 178.96f }, { 80.81f, 178.02f }, { 74.73f, 177.26f },
    { 72.51f, 180.91f }, { 71.34f, 182.84f }, { 70.85f, 186.21f }, { 71.58f, 188.98f }, { 74.22f, 198.96f }, { 78.45f, 212.73f },
    { 90.86f, 219.13f }, { 106.07f, 226.97f }, { 118.74f, 230.99f }, { 128.59f, 234.06f }, { 139.28f, 237.39f }, { 153.33f, 239.72f },
    { 154.44f, 249.78f }, { 155.38f, 258.32f }, { 158.40f, 276.82f }, { 149.18f, 276.80f }, { 140.14f, 276.77f }, { 127.76f, 274.72f },
    { 124.26f, 265.59f }, { 119.77f, 253.92f }, { 119.13f, 240.84f }, { 124.30f, 232.36f }, { 130.25f, 222.58f }, { 137.64f, 211.11f },
    { 144.25f, 201.96f }, { 151.62f, 191.75f }, { 158.21f, 182.22f }, { 170.86f, 177.05f }, { 182.50f, 172.30f }, { 197.67f, 167.25f },
    { 198.83f, 155.89f }, { 199.54f, 149.02f }, { 200.09f, 141.00f }, { 196.19f, 135.96f }, { 187.12f, 124.26f }, { 176.14f, 110.50f },
    { 165.31f, 103.92f }, { 154.38f, 97.28f }, { 144.75f, 95.07f }, { 135.16f, 92.30f }, { 124.47f, 89.22f }, { 103.18f, 83.87f },
    { 91.24f, 92.82f }, { 86.51f, 96.37f }, { 82.75f, 100.54f }, { 81.54f, 105.41f }, { 80.35f, 110.15f }, { 80.10f, 116.17f },
    { 82.75f, 122.03f }, { 87.04f, 131.53f }, { 94.67f, 143.70f }, { 107.47f, 146.23f }, { 124.19f, 149.53f }, { 149.45f, 149.62f },
    { 158.02f, 139.53f }, { 164.90f, 131.44f }, { 162.36f, 100.74f }, { 169.64f, 82.55f }, { 171.53f, 77.81f }, { 175.72f, 66.82f },
    { 187.76f, 64.76f }, { 200.08f, 62.64f }, { 209.54f, 63.53f }, { 214.06f, 67.66f }, { 219.51f, 72.64f }, { 224.06f, 77.21f },
    { 226.63f, 81.19f }, { 231.85f, 89.28f }, { 240.75f, 99.36f }, { 240.61f, 113.07f }, { 240.37f, 139.13f }, { 238.10f, 153.25f },
    { 228.46f, 159.53f }, { 217.55f, 166.66f }, { 210.19f, 175.95f }, { 199.50f, 182.08f }, { 190.00f, 187.54f }, { 175.95f, 189.86f },
    { 174.84f, 199.92f }, { 173.90f, 208.46f }, { 173.37f, 238.20f }, { 188.90f, 243.33f }, { 202.47f, 247.82f }, { 219.98f, 248.78f },
    { 232.82f, 240.68f }, { 241.85f, 234.97f }, { 262.53f, 226.11f }, { 265.09f, 210.26f }, { 269.34f, 183.89f }, { 271.32f, 145.95f },
    { 266.00f, 136.92f }, { 263.63f, 132.90f }, { 260.22f, 127.92f }, { 253.85f, 126.26f }, { 250.25f, 125.32f }, { 245.55f, 125.32f },
    { 243.20f, 127.50f }, { 240.85f, 129.68f }, { 240.35f, 134.07f }, { 241.82f, 137.72f }, { 244.67f, 144.82f }, { 247.17f, 151.17f },
    { 251.33f, 153.35f }, { 261.33f, 158.59f }, { 294.64f, 162.35f }, { 312.07f, 162.35f },
};
#define CURVES ((int)(sizeof(LINE) / sizeof(LINE[0]) - 1) / 3)

/* The part of the screen that the line and its strokes are in */
#define MAP_X      14
#define MAP_Y      16
#define MAP_WIDTH  306
#define MAP_HEIGHT 268
#define MARGIN     6     /* px. No stroke is further than this from the middle of the line */

/* A stroke along the line, or along the part that the dot has been. Each has an object with the box of its Figma layer,
 * and a map in PSRAM of how much of its colour each pixel has. LVGL's own lines only have a whole number of pixels as
 * their width, and would be drawn again from all their pieces whenever the dot moves. */
typedef struct {
    float width;
    lv_img_dsc_t map;  /* No data: there was no memory, so only the dot shows the way */
    lv_obj_t * obj;
} stroke_t;

static stroke_t s_squiggle = { .width = 2.25f };
static stroke_t s_gap      = { .width = 10 };    /* The background colour, so that the trail stays clear where it crosses the line */
static stroke_t s_trail    = { .width = 3.5f };

/* A place on the line */
typedef struct {
    int curve;
    float t;                 /* 0 to 1 in that curve */
    point_t point;
} place_t;

static lv_obj_t * s_text;    /* The instruction. Valid until the active phase */
static lv_obj_t * s_dot;     /* Valid only in the active phase */
static place_t s_place;      /* Of the dot */
static float s_distance;     /* px that it has gone */
static uint32_t s_time;      /* ms in the active phase */

/* The part of the line that the dot has been */
static struct { float left, top, right, bottom; } s_seen;

#ifdef UI_SIM
bool ui_RelaxSquiggle_no_memory;
int ui_RelaxSquiggle_maps;
#endif

/* ---- Along the line ---- */
static point_t point_at(int curve, float t)
{
    const point_t * p = &LINE[3 * curve];
    const float u = 1 - t, a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
    return (point_t){ a * p[0].x + b * p[1].x + c * p[2].x + d * p[3].x,
                      a * p[0].y + b * p[1].y + c * p[2].y + d * p[3].y };
}

/* px for each unit of t */
static float speed_at(int curve, float t)
{
    const point_t * p = &LINE[3 * curve];
    const float u = 1 - t, a = 3 * u * u, b = 6 * u * t, c = 3 * t * t;
    return hypotf(a * (p[1].x - p[0].x) + b * (p[2].x - p[1].x) + c * (p[3].x - p[2].x),
                  a * (p[1].y - p[0].y) + b * (p[2].y - p[1].y) + c * (p[3].y - p[2].y));
}

/* Goes a small distance on. False at the end of the line, where it stays */
static bool go_on(place_t * place, float distance)
{
    while(place->curve < CURVES) {
        const float half = place->t + distance / 2 / speed_at(place->curve, place->t);
        const float speed = speed_at(place->curve, LV_MIN(half, 1));
        if(place->t + distance / speed < 1) {
            place->t += distance / speed;
            place->point = point_at(place->curve, place->t);
            return true;
        }
        distance -= (1 - place->t) * speed;
        place->curve++;
        place->t = 0;
    }
    place->point = LINE[3 * CURVES];
    return false;
}

/* ---- Strokes ---- */
static uint8_t * allocate(size_t size)
{
#ifdef ESP_PLATFORM
    return heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM);
#else
    if(ui_RelaxSquiggle_no_memory) return NULL;
    uint8_t * memory = calloc(1, size);
    if(memory) ui_RelaxSquiggle_maps++;
    return memory;
#endif
}

/* Adds a straight piece with round ends, and smooth edges */
static void add_piece(stroke_t * stroke, point_t from, point_t to)
{
    if(!stroke->map.data) return;
    uint8_t * map = (uint8_t *)stroke->map.data;
    const float edge = stroke->width / 2 + 0.5f;  /* Where the last pixel has nothing of it any more */
    const float dx = to.x - from.x, dy = to.y - from.y, square = dx * dx + dy * dy;
    const int left = (int)(fminf(from.x, to.x) - edge), right = (int)(fmaxf(from.x, to.x) + edge);
    const int top = (int)(fminf(from.y, to.y) - edge), bottom = (int)(fmaxf(from.y, to.y) + edge);
    for(int y = top; y <= bottom; y++) {
        for(int x = left; x <= right; x++) {
            const float px = (float)x + 0.5f - from.x, py = (float)y + 0.5f - from.y;
            const float along = square > 0 ? LV_CLAMP(0, (px * dx + py * dy) / square, 1) : 0;
            const float off_x = px - along * dx, off_y = py - along * dy;
            const float cover = edge - sqrtf(off_x * off_x + off_y * off_y);
            if(cover <= 0) continue;
            const uint8_t value = cover >= 1 ? 255 : (uint8_t)(cover * 255);
            uint8_t * pixel = &map[(y - MAP_Y) * MAP_WIDTH + x - MAP_X];
            if(*pixel < value) *pixel = value;
        }
    }
}

static void on_draw(lv_event_t * e)
{
    const stroke_t * stroke = lv_event_get_user_data(e);
    if(lv_event_get_code(e) == LV_EVENT_REFR_EXT_DRAW_SIZE) {
        lv_event_set_ext_draw_size(e, MARGIN);
    }
    else if(lv_event_get_code(e) == LV_EVENT_DRAW_MAIN && stroke->map.data) {
        lv_obj_t * screen = lv_obj_get_parent(stroke->obj);
        const lv_coord_t x = (lv_coord_t)(screen->coords.x1 + MAP_X), y = (lv_coord_t)(screen->coords.y1 + MAP_Y);
        const lv_area_t area = { x, y, (lv_coord_t)(x + MAP_WIDTH - 1), (lv_coord_t)(y + MAP_HEIGHT - 1) };
        lv_draw_img_dsc_t image;
        lv_draw_img_dsc_init(&image);
        lv_obj_init_draw_img_dsc(stroke->obj, LV_PART_MAIN, &image);
        lv_draw_img(lv_event_get_draw_ctx(e), &image, &area, &stroke->map);
    }
}

static void add_stroke(stroke_t * stroke, lv_obj_t * screen, lv_color_t color)
{
    stroke->map = (lv_img_dsc_t){
        .header = { .cf = LV_IMG_CF_ALPHA_8BIT, .w = MAP_WIDTH, .h = MAP_HEIGHT },
        .data_size = MAP_WIDTH * MAP_HEIGHT,
        .data = allocate(MAP_WIDTH * MAP_HEIGHT),
    };
    stroke->obj = lv_obj_create(screen);
    lv_obj_remove_style_all(stroke->obj);
    lv_obj_clear_flag(stroke->obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_img_recolor(stroke->obj, color, 0);
    lv_obj_set_style_img_recolor_opa(stroke->obj, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(stroke->obj, on_draw, LV_EVENT_ALL, stroke);
    lv_obj_refresh_ext_draw_size(stroke->obj);
}

static void free_stroke(stroke_t * stroke)
{
    if(!stroke->map.data) return;
    lv_img_cache_invalidate_src(&stroke->map);
    free((void *)stroke->map.data);
    stroke->map.data = NULL;
#ifdef UI_SIM
    ui_RelaxSquiggle_maps--;
#endif
}

/* ---- The dot and its trail ---- */
static void see(point_t point)
{
    s_seen.left = fminf(s_seen.left, point.x);
    s_seen.top = fminf(s_seen.top, point.y);
    s_seen.right = fmaxf(s_seen.right, point.x);
    s_seen.bottom = fmaxf(s_seen.bottom, point.y);
}

static void fit_to_seen(lv_obj_t * obj)
{
    lv_obj_set_pos(obj, (lv_coord_t)s_seen.left, (lv_coord_t)s_seen.top);
    lv_obj_set_size(obj, (lv_coord_t)ceilf(s_seen.right - s_seen.left), (lv_coord_t)ceilf(s_seen.bottom - s_seen.top));
}

static void place_dot(void)
{
    lv_obj_set_pos(s_dot, (lv_coord_t)lroundf(s_place.point.x - DOT / 2.0f), (lv_coord_t)lroundf(s_place.point.y - DOT / 2.0f));
}

/* Moves the dot so far along the line. Redraws only what that changes, because it happens 50 times a second */
static void move_dot(float distance)
{
    const point_t before = s_place.point;
    lv_area_t changed = { (lv_coord_t)before.x, (lv_coord_t)before.y, (lv_coord_t)before.x, (lv_coord_t)before.y };
    while(s_distance < distance) {
        const float step = fminf(distance - s_distance, STEP);
        const point_t from = s_place.point;
        go_on(&s_place, step);
        s_distance += step;
        add_piece(&s_gap, from, s_place.point);
        add_piece(&s_trail, from, s_place.point);
        see(s_place.point);
        const lv_coord_t x = (lv_coord_t)s_place.point.x, y = (lv_coord_t)s_place.point.y;
        changed = (lv_area_t){ LV_MIN(changed.x1, x), LV_MIN(changed.y1, y), LV_MAX(changed.x2, x), LV_MAX(changed.y2, y) };
    }

    /* LVGL would draw all of an object again when its size changes, but here the rest of it stays the same */
    lv_obj_t * screen = lv_obj_get_parent(s_dot);
    lv_obj_update_layout(screen);
    lv_disp_enable_invalidation(NULL, false);
    fit_to_seen(s_gap.obj);
    fit_to_seen(s_trail.obj);
    lv_obj_update_layout(screen);
    lv_disp_enable_invalidation(NULL, true);
    lv_area_increase(&changed, MARGIN, MARGIN);
    lv_area_move(&changed, screen->coords.x1, screen->coords.y1);
    lv_obj_invalidate_area(screen, &changed);
    place_dot();
}

/* ---- The activity ---- */
static void start(void)
{
    lv_obj_t * screen = lv_obj_get_parent(s_text);
    lv_obj_del(s_text);  /* It has faded */

    s_time = 0;
    s_distance = 0;
    s_place = (place_t){ .point = LINE[0] };
    s_seen.left = s_seen.right = LINE[0].x;
    s_seen.top = s_seen.bottom = LINE[0].y;

    /* Figma 58775:1115 */
    add_stroke(&s_gap, screen, ui_colors.background);
    UI_NAME(s_gap.obj, "TrailGap");

    /* Figma 58775:1116 */
    add_stroke(&s_trail, screen, ui_colors.text_blue);
    UI_NAME(s_trail.obj, "Trail");

    /* Figma 58775:1117 */
    s_dot = lv_obj_create(screen);
    lv_obj_remove_style_all(s_dot);
    lv_obj_clear_flag(s_dot, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_dot, DOT, DOT);
    lv_obj_set_style_radius(s_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_dot, ui_colors.text_blue, 0);
    lv_obj_set_style_bg_opa(s_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_dot, ui_colors.background, 0);
    lv_obj_set_style_border_width(s_dot, 3, 0);
    place_dot();
    UI_NAME(s_dot, "LeadDot");
    lv_obj_fade_in(s_dot, 400, 0);
}

static void tick(uint32_t ms)
{
    s_time = LV_MIN(s_time + ms, PASS_MS);
    move_dot(LENGTH * (float)s_time / PASS_MS);
    if(s_time == PASS_MS) ui_Relax_finish(false);
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");

    /* Figma 61:305 */
    add_stroke(&s_squiggle, screen, ui_colors.accent);
    lv_obj_set_pos(s_squiggle.obj, 20, 23);
    lv_obj_set_size(s_squiggle.obj, 292, 254);
    UI_NAME(s_squiggle.obj, "Squiggle");
    place_t place = { .point = LINE[0] };
    for(bool more = true; more;) {
        const point_t from = place.point;
        more = go_on(&place, STEP);
        add_piece(&s_squiggle, from, place.point);
    }

    /* Figma 61:307. There the line is on top of it, but see-through. In its solid colour here it would cross out letters */
    s_text = lv_label_create(screen);
    lv_obj_add_style(s_text, &ui_style_text_instruction, 0);
    lv_obj_set_style_text_align(s_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(s_text, "follow the\nsquiggle with\nyour mind");
    lv_obj_set_style_text_line_space(s_text, 1, 0);  /* Figma has 41 px for each line */
    lv_obj_set_pos(s_text, 24, 204);
    lv_obj_set_size(s_text, 300, 141);
    UI_NAME(s_text, "Instruction");

    ui_Relax_begin(screen, &(ui_relax_activity_t){ .instruction = s_text, .start = start, .tick = tick });
}

static void destroy(void)
{
    free_stroke(&s_squiggle);
    free_stroke(&s_gap);
    free_stroke(&s_trail);
}

const ui_screen_t ui_RelaxSquiggleScreen = {
    .name = "RelaxSquiggleScreen",
    .create = create,
    .destroy = destroy,
};
