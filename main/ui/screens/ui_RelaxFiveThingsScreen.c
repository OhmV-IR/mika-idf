#include "../ui.h"

#define THINGS     5
#define RING_MS    400  /* How long the empty ring takes to appear, and then each part to fill */
#define FADE_MS    400  /* For the texts, like RelaxControls */

/* Each part of the ring has 72 degrees, and leaves 2 free at both ends */
#define PART_START 2
#define PART_END   70
#define EMPTY_OPA  28  /* 11% of ui_colors.tint is ui_colors.accent_soft, but the dots show through it */

/* The dots of the design, by row and column. They are 20.25 px apart, from 10.125. Each is how much of a colour covers the
 * background, in percent, where 0 is no dot. The strong ones have another colour and are a little smaller */
#define DOTS   18
#define STRONG 25
static const uint8_t DOT[DOTS][DOTS] = {
    {  0,  0,  0,  0,  0,  0, 14, 14, 20, 26, 29, 29,  0,  0,  0,  0,  0,  0 },
    {  0,  0,  0,  0, 14, 15, 12, 15, 12, 15, 11, 27, 20, 15,  0,  0,  0,  0 },
    {  0,  0,  0, 18, 13, 14, 19, 18, 12, 12, 18, 22, 16, 15, 18,  0,  0,  0 },
    {  0,  0, 13, 19, 18, 16, 20, 20, 12, 16, 14, 23, 14, 13, 18, 18,  0,  0 },
    {  0, 20, 15, 16, 17, 14, 20, 20, 14, 12, 16, 16, 12, 20, 20, 18, 13,  0 },
    {  0, 14, 12, 13, 12, 15, 20, 20, 17, 14, 12, 13, 16, 20, 21, 16, 14,  0 },
    { 31, 18, 14, 16, 13, 16, 19, 19, 19, 15, 13, 14, 19, 20, 20, 20, 15,  0 },
    { 28, 22, 18, 19, 16, 15, 17, 18, 20, 15, 12, 17, 19, 21, 21, 20, 17, 12 },
    { 20, 33, 26, 19, 12, 18, 18, 18, 20, 16, 20, 15, 20, 20, 20, 20, 19, 16 },
    { 30, 19, 13, 12, 18, 19, 17, 18, 18, 15, 16, 13, 16, 20, 20, 18, 13, 13 },
    { 28, 16, 19, 20, 19, 20, 16, 13, 14, 16, 12, 16, 13, 13, 13, 18, 16, 14 },
    { 32, 20, 14, 19, 19, 18, 12, 13, 17, 12, 15, 16, 12, 15, 16, 12, 11,  0 },
    {  0, 25, 16, 18, 18, 18, 16, 16, 18, 14, 18, 18, 15, 13, 12, 16, 17,  0 },
    {  0, 12, 19, 21, 21, 20, 19, 19, 18, 16, 11, 17, 22, 34, 42, 36,  0,  0 },
    {  0,  0, 19, 21, 20, 21, 18, 18, 19, 12, 15, 19, 31, 45, 48, 40,  0,  0 },
    {  0,  0,  0, 13, 13, 12, 13, 12, 17, 20, 19, 27, 31, 32, 32,  0,  0,  0 },
    {  0,  0,  0,  0, 24, 24, 16, 18, 19, 17, 14, 18, 22,  0,  0,  0,  0,  0 },
    {  0,  0,  0,  0,  0,  0,  0, 21, 12, 12, 12,  0,  0,  0,  0,  0,  0,  0 },
};

/* Valid only while the screen is open */
static lv_obj_t * s_screen, * s_text, * s_hint;  /* The hint only from start on */
static lv_obj_t * s_parts[THINGS];
static int s_found;
static bool s_finger_down;  /* At the last tick */
static bool s_slid_here;    /* This touch began on RelaxControls, and slid off to cancel. It is not a thing */

static void draw_dots(lv_event_t * e)
{
    lv_draw_ctx_t * draw = lv_event_get_draw_ctx(e);
    const lv_obj_t * dots = lv_event_get_target(e);
    lv_draw_rect_dsc_t dot;
    lv_draw_rect_dsc_init(&dot);
    dot.radius = LV_RADIUS_CIRCLE;

    for(int row = 0; row < DOTS; row++) {
        for(int column = 0; column < DOTS; column++) {
            const uint8_t percent = DOT[row][column];
            if(percent == 0) continue;
            const bool strong = percent >= STRONG;
            const int size = strong ? 8 : 9;
            lv_area_t area;
            area.x1 = (lv_coord_t)(dots->coords.x1 + (81 * (2 * column + 1) - 4 * size + 4) / 8);  /* Rounded */
            area.y1 = (lv_coord_t)(dots->coords.y1 + (81 * (2 * row + 1) - 4 * size + 4) / 8);
            area.x2 = (lv_coord_t)(area.x1 + size - 1);
            area.y2 = (lv_coord_t)(area.y1 + size - 1);
            if(!_lv_area_is_on(&area, draw->clip_area)) continue;
            dot.bg_color = strong ? ui_colors.text_blue : ui_colors.tint;
            dot.bg_opa = (lv_opa_t)(percent * LV_OPA_COVER / 100);
            lv_draw_rect(draw, &dot, &area);
        }
    }
}

static void set_empty(void * part, int32_t angle)
{
    lv_arc_set_bg_end_angle(part, (uint16_t)angle);
}

static void set_full(void * part, int32_t angle)
{
    lv_arc_set_end_angle(part, (uint16_t)angle);
}

/* Draws a part from its start to its end. Only what is new is drawn, while a fade would draw the whole screen each time.
 * Short enough for an animation, which is deleted with the part */
static void sweep(lv_obj_t * part, lv_anim_exec_xcb_t set)
{
    lv_anim_t anim;
    lv_anim_init(&anim);
    lv_anim_set_var(&anim, part);
    lv_anim_set_exec_cb(&anim, set);
    lv_anim_set_values(&anim, PART_START, PART_END);
    lv_anim_set_time(&anim, RING_MS);
    lv_anim_set_path_cb(&anim, lv_anim_path_ease_in_out);
    lv_anim_start(&anim);
}

static void add_part(int i)
{
    static const char * const NAMES[THINGS] = { "RingPart1", "RingPart2", "RingPart3", "RingPart4", "RingPart5" };
    lv_obj_t * part = lv_arc_create(s_screen);
    lv_obj_remove_style_all(part);
    lv_obj_clear_flag(part, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(part, 6, 6);
    lv_obj_set_size(part, 348, 348);
    lv_obj_set_style_arc_width(part, 14, LV_PART_MAIN);
    lv_obj_set_style_arc_color(part, ui_colors.tint, LV_PART_MAIN);
    lv_obj_set_style_arc_opa(part, EMPTY_OPA, LV_PART_MAIN);
    lv_obj_set_style_arc_width(part, 14, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(part, ui_colors.text_blue, LV_PART_INDICATOR);
    lv_arc_set_rotation(part, (uint16_t)((270 + i * 72) % 360));  /* The first one starts at the top */
    lv_arc_set_bg_angles(part, PART_START, PART_START);
    lv_arc_set_angles(part, PART_START, PART_START);  /* Empty */
    UI_NAME(part, NAMES[i]);
    LV_UNUSED(NAMES);
    s_parts[i] = part;
    sweep(part, set_empty);
}

static void on_press(lv_event_t * e)
{
    LV_UNUSED(e);
    s_slid_here = s_finger_down;
}

static void on_tap(lv_event_t * e)
{
    LV_UNUSED(e);
    if(s_found == THINGS || s_slid_here) return;

    sweep(s_parts[s_found], set_full);
    if(++s_found < THINGS) return;
    /* Figma 58775:1045 */
    lv_label_set_text_static(s_text, "You found\nall 5! :D");
    lv_obj_fade_in(s_text, FADE_MS, 0);
    lv_obj_del(s_hint);
    ui_Relax_finish(true);
}

static void start(void)
{
    /* Figma 58775:1029 to 58775:1033 */
    for(int i = 0; i < THINGS; i++) add_part(i);

    /* Figma 58775:1034 */
    s_hint = lv_label_create(s_screen);
    lv_obj_add_style(s_hint, &ui_style_text_label, 0);
    lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(s_hint, "Tap for each one");
    lv_obj_set_pos(s_hint, 80, 240);
    lv_obj_set_size(s_hint, 200, 20);
    lv_obj_fade_in(s_hint, FADE_MS, 0);
    UI_NAME(s_hint, "TapHint");
}

static void tick(uint32_t ms)
{
    LV_UNUSED(ms);
    s_finger_down = lv_indev_get_next(NULL)->proc.state == LV_INDEV_STATE_PRESSED;
}

static void create(lv_obj_t * screen)
{
    s_screen = screen;
    s_found = 0;
    s_finger_down = false;
    UI_NAME(screen, "Background");
    /* Touches reach it only in the active phase. A swipe is not a tap */
    lv_obj_add_event_cb(screen, on_press, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(screen, on_tap, LV_EVENT_CLICKED, NULL);

    /* Figma 55:270 */
    lv_obj_t * dots = lv_obj_create(screen);
    lv_obj_remove_style_all(dots);
    lv_obj_clear_flag(dots, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(dots, 360, 360);
    lv_obj_add_event_cb(dots, draw_dots, LV_EVENT_DRAW_MAIN, NULL);
    UI_NAME(dots, "DotPattern");

    /* Figma 57:209 */
    s_text = lv_label_create(screen);
    lv_obj_add_style(s_text, &ui_style_text_instruction, 0);
    lv_obj_add_style(s_text, &ui_style_text_black, 0);
    lv_obj_set_style_text_align(s_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(s_text, "Name 5 things\nyou can see");
    lv_obj_set_pos(s_text, 31, 146);
    lv_obj_set_style_text_line_space(s_text, 1, 0);  /* 40.5 px in Figma */
    lv_obj_set_size(s_text, 307, 141);
    UI_NAME(s_text, "Instruction");

    /* The text stays, so the active phase begins at once. It waits for as long as the user needs */
    ui_Relax_begin(screen, &(ui_relax_activity_t){ .instruction = NULL, .start = start, .tick = tick, .waits = true });
}

const ui_screen_t ui_RelaxFiveThingsScreen = {
    .name = "RelaxFiveThingsScreen",
    .create = create,
};
