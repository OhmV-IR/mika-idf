/**
 * @file ui_RelaxBreatheScreen.c
 * Four waves rise while breathing in and fall while breathing out. They rest in between until the first breath in.
 *
 * The waves are drawn straight into LVGL's buffer, one line of pixels at a time. LVGL has no shape like them, and a
 * picture of each would be large and could only move by whole pixels, which shows when something moves this slowly.
 */
#include "../ui.h"

#include <math.h>

#define BREATHS     5
#define IN_MS       4000
#define OUT_MS      6000

#define SIDE        360  /* px, of the screen */
#define WAVES       4
#define POINTS      21   /* Of the edge of a wave, from x = FIRST_X */
#define POINT_PX    20   /* From one to the next */
#define FIRST_X     (-20)
#define UNIT        64   /* s_edges counts in 1/64 px */
#define PART_PX     90   /* What changed is drawn again in parts this wide, because a slope as a whole has a tall box */
#define PARTS       (SIDE / PART_PX)

/* Where each edge is before the first breath, in px from the top. Figma 81:205 is a shader, and these are its values */
static const float REST[WAVES][POINTS] = {
    {76.0f, 84.4f, 91.6f, 96.8f, 99.7f, 99.8f, 97.3f, 92.7f, 86.8f, 80.7f, 75.3f,
     71.0f, 67.9f, 65.8f, 64.3f, 63.2f, 62.1f, 60.6f, 58.7f, 56.5f, 54.4f},
    {143.4f, 151.3f, 158.8f, 165.1f, 169.8f, 172.4f, 172.3f, 169.6f, 164.3f, 157.4f, 149.9f,
     143.2f, 137.9f, 134.2f, 132.1f, 131.1f, 130.8f, 130.8f, 130.8f, 130.6f, 130.2f},
    {205.8f, 213.2f, 220.9f, 228.4f, 234.9f, 240.1f, 243.2f, 244.0f, 242.1f, 237.7f, 231.5f,
     224.3f, 217.5f, 211.8f, 207.7f, 205.1f, 203.8f, 203.3f, 203.1f, 202.9f, 202.6f},
    {269.4f, 276.1f, 283.9f, 292.2f, 300.3f, 307.5f, 313.0f, 316.2f, 316.7f, 314.4f, 309.8f,
     303.5f, 296.7f, 290.2f, 284.8f, 280.8f, 278.2f, 276.8f, 276.1f, 275.7f, 275.2f},
};

/* While breathing, all four have this shape. Figma 58775:978 to 58775:981, and 58775:993 to 58775:996 */
static const float SHAPE[POINTS] = {
    0.0f, 8.8f, 20.0f, 30.0f, 39.0f, 46.0f, 51.0f, 53.7f, 54.0f, 51.5f, 47.0f,
    40.8f, 34.0f, 28.1f, 23.0f, 18.9f, 16.0f, 14.5f, 14.0f, 14.4f, 15.0f,
};
static const float FULL[WAVES] = {-12, 60, 134, 207};    /* Where it begins after breathing in, in px from the top */
static const float EMPTY[WAVES] = {78, 150, 224, 297};   /* And after breathing out */

typedef enum { AT_REST, BREATHED_IN, BREATHED_OUT } pose_t;

/* Valid only while the screen is open */
static lv_obj_t * s_waves;
static lv_obj_t * s_words, * s_count;     /* NULL before the active phase */
static int16_t (*s_edges)[SIDE];          /* Of each wave, at each x. Only for drawing. NULL if there was no memory */
static uint32_t s_time;                   /* ms in the active phase */
static int s_step;                        /* What the words say: 0 for the first breath in, 1 for the first one out... */

/* ---- Where the waves are ---- */
static float point_at(pose_t pose, int wave, int point)
{
    if(pose == AT_REST) return REST[wave][point];
    return SHAPE[point] + (pose == BREATHED_IN ? FULL[wave] : EMPTY[wave]);
}

/* Moves the waves to where they are between two poses, and asks LVGL to draw what that changes */
static void move_waves(pose_t from, pose_t to, float progress)
{
    if(!s_edges) return;
    for(int wave = 0; wave < WAVES; wave++) {
        float points[POINTS];
        for(int i = 0; i < POINTS; i++) {
            const float start = point_at(from, wave, i);
            points[i] = start + (point_at(to, wave, i) - start) * progress;
        }
        int16_t * const edge = s_edges[wave];
        for(int part = 0; part < PARTS; part++) {
            int highest = INT16_MAX, lowest = INT16_MIN;
            for(int x = part * PART_PX; x < (part + 1) * PART_PX; x++) {
                /* A smooth curve through the points (Catmull-Rom), as in Figma */
                const float * const p = &points[(x - FIRST_X) / POINT_PX - 1];
                const float t = (float)((x - FIRST_X) % POINT_PX) / POINT_PX;
                const float y = p[1] + 0.5f * t * (p[2] - p[0] + t * (2 * p[0] - 5 * p[1] + 4 * p[2] - p[3] +
                                                                    t * (3 * (p[1] - p[2]) + p[3] - p[0])));
                const int16_t now = (int16_t)lroundf(y * UNIT);
                if(now == edge[x]) continue;
                highest = LV_MIN3(highest, now, edge[x]);
                lowest = LV_MAX3(lowest, now, edge[x]);
                edge[x] = now;
            }
            if(highest > lowest) continue;  /* Nothing moved */
            lv_area_t changed = {
                .x1 = (lv_coord_t)(part * PART_PX), .x2 = (lv_coord_t)((part + 1) * PART_PX - 1),
                .y1 = (lv_coord_t)LV_MAX(highest / UNIT, 0), .y2 = (lv_coord_t)(lowest / UNIT),
            };
            lv_obj_invalidate_area(s_waves, &changed);
        }
    }
}

/* ---- Drawing them ---- */
static void draw_waves(lv_draw_ctx_t * ctx)
{
    lv_area_t area;
    if(!_lv_area_intersect(&area, ctx->clip_area, &s_waves->coords)) return;

    /* Those of the shader, which mixes them from the background and two others. Made from the theme's colours, so that
     * they change with it: #CACBFC, #C2C6FA, #8B96CA and #354D81 with the first theme, or as near as makes no difference */
    const lv_color_t deepest = lv_color_mix(ui_colors.text_blue, ui_colors.text, 217);
    const lv_color_t colors[WAVES] = {
        lv_color_mix(ui_colors.accent_soft, ui_colors.background, 153), ui_colors.accent_soft,
        lv_color_mix(deepest, ui_colors.accent_soft, 101), deepest,
    };

    const int width = lv_area_get_width(&area);
    lv_color_t * line = (lv_color_t *)ctx->buf + (area.y1 - ctx->buf_area->y1) * lv_area_get_width(ctx->buf_area) +
                        area.x1 - ctx->buf_area->x1;
    int highest[WAVES], lowest[WAVES];  /* Of the part that is drawn */
    for(int wave = 0; wave < WAVES; wave++) {
        highest[wave] = INT16_MAX;
        lowest[wave] = INT16_MIN;
        for(int x = area.x1; x <= area.x2; x++) {
            highest[wave] = LV_MIN(highest[wave], s_edges[wave][x]);
            lowest[wave] = LV_MAX(lowest[wave], s_edges[wave][x]);
        }
    }

    for(int y = area.y1; y <= area.y2; y++, line += lv_area_get_width(ctx->buf_area)) {
        const int top = y * UNIT, bottom = top + UNIT;
        /* First the wave that covers the whole line, and then the edges that cross it */
        int wave = WAVES - 1;
        while(wave >= 0 && lowest[wave] > top) wave--;
        lv_color_fill(line, wave < 0 ? ui_colors.background : colors[wave], (uint32_t)width);
        for(wave++; wave < WAVES; wave++) {
            if(highest[wave] >= bottom) continue;
            const int16_t * const edge = &s_edges[wave][area.x1];
            for(int x = 0; x < width; x++) {
                const int covered = bottom - edge[x];  /* How much of this pixel */
                if(covered >= UNIT) line[x] = colors[wave];
                else if(covered > 0) line[x] = lv_color_mix(colors[wave], line[x], (uint8_t)(covered * 255 / UNIT));
            }
        }
    }
}

static void on_waves(lv_event_t * e)
{
    if(!s_edges) return;
    if(lv_event_get_code(e) == LV_EVENT_DRAW_MAIN) draw_waves(lv_event_get_draw_ctx(e));
    if(lv_event_get_code(e) == LV_EVENT_COVER_CHECK) {
        /* Nothing below them needs to be drawn */
        lv_cover_check_info_t * const info = lv_event_get_param(e);
        if(info->res != LV_COVER_RES_MASKED && _lv_area_is_in(info->area, &s_waves->coords, 0)) info->res = LV_COVER_RES_COVER;
    }
}

/* ---- Breathing ---- */
static void show_time(void)
{
    const uint32_t breath = s_time / (IN_MS + OUT_MS), time = s_time % (IN_MS + OUT_MS);
    if(breath >= BREATHS) {
        move_waves(BREATHED_IN, BREATHED_OUT, 1);  /* All the way out */
        return;
    }
    const bool in = time < IN_MS;
    const float t = in ? (float)time / IN_MS : (float)(time - IN_MS) / OUT_MS;
    const pose_t before_in = breath == 0 ? AT_REST : BREATHED_OUT;
    move_waves(in ? before_in : BREATHED_IN, in ? BREATHED_IN : BREATHED_OUT, t * t * (3 - 2 * t));  /* Slow at both ends */

    const int step = (int)breath * 2 + !in;
    if(step == s_step) return;
    s_step = step;
    lv_label_set_text_static(s_words, in ? "Breathe in" : "Breathe out");
    lv_label_set_text_fmt(s_count, "%d of %d", (int)breath + 1, BREATHS);
}

static lv_obj_t * add_text(lv_style_t * style, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * label = lv_label_create(lv_obj_get_parent(s_waves));
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    return label;
}

static void start(void)
{
    /* Figma 58775:982 and 58775:997 */
    s_words = add_text(&ui_style_text_instruction, 60, 24, 240, 41);
    UI_NAME(s_words, "Instruction");

    /* Figma 58775:983 and 58775:998 */
    s_count = add_text(&ui_style_text_label, 130, 66, 100, 20);
    UI_NAME(s_count, "BreathCount");

    s_time = 0;
    s_step = -1;
    show_time();
}

static void tick(uint32_t ms)
{
    s_time += ms;
    show_time();
    if(s_time >= BREATHS * (IN_MS + OUT_MS)) ui_Relax_finish(false);
}

static void create(lv_obj_t * screen)
{
    s_words = s_count = NULL;

    /* Figma 81:205, 58775:977 and 58775:992 */
    s_waves = lv_obj_create(screen);
    lv_obj_remove_style_all(s_waves);
    lv_obj_clear_flag(s_waves, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_waves, SIDE, SIDE);
    lv_obj_add_event_cb(s_waves, on_waves, LV_EVENT_ALL, NULL);
    UI_NAME(s_waves, "Waves");
    s_edges = lv_mem_alloc(sizeof(int16_t[WAVES][SIDE]));
    if(s_edges) lv_memset_00(s_edges, sizeof(int16_t[WAVES][SIDE]));
    move_waves(AT_REST, AT_REST, 0);

    /* Figma 57:218 */
    lv_obj_t * text = add_text(&ui_style_text_instruction, 90, 24, 195, 147);
    lv_label_set_text_static(text, "Breathe in\nand out");
    UI_NAME(text, "Instruction");

    ui_Relax_begin(screen, &(ui_relax_activity_t){ .instruction = text, .start = start, .tick = tick });
}

#ifdef UI_SIM
uint32_t ui_RelaxBreatheScreen_time(void) { return s_time; }
float ui_RelaxBreatheScreen_edge(int wave, int x) { return (float)s_edges[wave][x] / UNIT; }
#endif

static void destroy(void)
{
    lv_mem_free(s_edges);
    s_edges = NULL;
}

const ui_screen_t ui_RelaxBreatheScreen = {
    .name = "RelaxBreatheScreen",
    .create = create,
    .destroy = destroy,
};
