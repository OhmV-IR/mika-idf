#include "../ui.h"

#include <math.h>

#define DOT           30    /* px */
#define DOT_EDGE      4
#define DOT_AROUND    8     /* px beside the dot that also belong to it, for a finger */
#define CATCH_UP_MS   30.0f /* The line covers two thirds of its way to the finger in this time. A finger is read as often */
#define CLOSE_ENOUGH  0.5f  /* px */
#define END_NEAR      24.0f /* px. The line ends on the edge of the glass, where a finger does not reach */
#define REACTION_MS   500

/* Valid only while the screen is open */
static lv_obj_t * s_spiral, * s_dot, * s_text;
static float s_finger;  /* How far along the spiral the finger came */
static float s_filled;  /* How far the line is filled, which follows the finger smoothly */

/* An object that draws nothing, with the place of the filled part, so that ui-check can compare it and the bench can
 * tell how far it is. The other firmware needs no such object */
#if defined(UI_SIM) || CONFIG_BENCH
static lv_obj_t * s_traced;

static void create_traced(lv_obj_t * screen)
{
    s_traced = lv_obj_create(screen);
    lv_obj_remove_style_all(s_traced);
    lv_obj_clear_flag(s_traced, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_traced, LV_OBJ_FLAG_HIDDEN);
}

static void show_traced(void)
{
    float left = LV_HOR_RES, top = LV_VER_RES, right = 0, bottom = 0;
    for(float angle = 0;; angle = LV_MIN(ui_Spiral_ahead(angle, 8), s_filled)) {
        float x, y;
        ui_Spiral_point(angle, &x, &y);
        left = LV_MIN(left, x);
        right = LV_MAX(right, x);
        top = LV_MIN(top, y);
        bottom = LV_MAX(bottom, y);
        if(angle >= s_filled) break;
    }
    lv_disp_enable_invalidation(NULL, false);  /* It would have everything in its place drawn again */
    lv_obj_clear_flag(s_traced, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(s_traced, (lv_coord_t)lroundf(left), (lv_coord_t)lroundf(top));
    lv_obj_set_size(s_traced, (lv_coord_t)lroundf(right - left), (lv_coord_t)lroundf(bottom - top));
    lv_obj_update_layout(s_traced);
    lv_disp_enable_invalidation(NULL, true);
    UI_NAME(s_traced, "TracedLine");  /* Figma 58775:1010 and 58775:1023 */
}
#else
static void create_traced(lv_obj_t * screen) { LV_UNUSED(screen); }
static void show_traced(void) {}
#endif

static void show_filled(void)
{
    float x, y;
    ui_Spiral_fill(s_spiral, s_filled);
    ui_Spiral_point(s_filled, &x, &y);
    lv_obj_set_pos(s_dot, (lv_coord_t)(lroundf(x) - DOT / 2), (lv_coord_t)(lroundf(y) - DOT / 2));
    show_traced();
}

static void on_finger(lv_event_t * e)
{
    LV_UNUSED(e);
    lv_point_t point;
    lv_indev_get_point(lv_indev_get_act(), &point);
    s_finger = ui_Spiral_follow(s_finger, point.x, point.y);
    if(ui_Spiral_ahead(s_finger, END_NEAR) >= UI_SPIRAL_END) s_finger = UI_SPIRAL_END;
}

static void set_paleness(void * spiral, int32_t paleness)
{
    ui_Spiral_fade(spiral, (lv_opa_t)paleness);
}

static void react(void)
{
    lv_obj_add_flag(s_dot, LV_OBJ_FLAG_HIDDEN);
    UI_NAME(s_dot, NULL);

    /* Goes with the screen, because its var is a widget */
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_spiral);
    lv_anim_set_exec_cb(&a, set_paleness);
    lv_anim_set_values(&a, 0, LV_OPA_COVER);
    lv_anim_set_time(&a, REACTION_MS);
    lv_anim_start(&a);

    /* Figma 58775:1022 */
    lv_label_set_text_static(s_text, "Lovely. :)");
    lv_obj_set_y(s_text, 149);
    lv_obj_clear_flag(s_text, LV_OBJ_FLAG_HIDDEN);
    lv_obj_fade_in(s_text, REACTION_MS, 0);
    UI_NAME(s_text, "Instruction");
}

static void start(void)
{
    UI_NAME(s_text, NULL);  /* Hidden now */
    UI_NAME(s_dot, "FingerDot");
    lv_obj_clear_flag(s_dot, LV_OBJ_FLAG_HIDDEN);
    show_filled();
}

static void tick(uint32_t ms)
{
    /* RelaxControls are there now. The line passes so close to them that a finger on the dot would leave the session */
    lv_obj_move_foreground(s_dot);
    if(s_filled >= s_finger) return;

    const float next = s_finger + (s_filled - s_finger) * expf(-(float)ms / CATCH_UP_MS);
    s_filled = ui_Spiral_ahead(next, CLOSE_ENOUGH) >= s_finger ? s_finger : next;
    show_filled();
    if(s_filled < UI_SPIRAL_END) return;
    react();
    ui_Relax_finish(true);
}

/* Something to trace on. It keeps all drags for itself */
static void make_traceable(lv_obj_t * obj)
{
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(obj, on_finger, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(obj, on_finger, LV_EVENT_PRESSING, NULL);
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_finger = s_filled = 0;

    /* Figma 57:219 */
    s_spiral = ui_Spiral_create(screen);
    UI_NAME(s_spiral, "Spiral");
    create_traced(screen);

    lv_obj_t * everywhere = lv_obj_create(screen);
    make_traceable(everywhere);
    lv_obj_set_size(everywhere, LV_HOR_RES, LV_VER_RES);

    /* Figma 58775:1011 */
    s_dot = lv_obj_create(screen);
    make_traceable(s_dot);
    lv_obj_set_size(s_dot, DOT, DOT);
    lv_obj_set_ext_click_area(s_dot, DOT_AROUND);
    lv_obj_set_style_radius(s_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_dot, ui_colors.text_blue, 0);
    lv_obj_set_style_bg_opa(s_dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(s_dot, ui_colors.background, 0);
    lv_obj_set_style_border_width(s_dot, DOT_EDGE, 0);
    lv_obj_add_flag(s_dot, LV_OBJ_FLAG_HIDDEN);

    /* Figma 60:222 */
    s_text = lv_label_create(screen);
    lv_obj_add_style(s_text, &ui_style_text_instruction, 0);
    lv_obj_set_style_text_align(s_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(s_text, "Trace the spiral\nwith your finger");
    lv_obj_set_style_text_line_space(s_text, 1, 0);  /* This and the place are where its letters are in Figma */
    lv_obj_set_pos(s_text, 40, 128);
    lv_obj_set_size(s_text, 281, 180);
    UI_NAME(s_text, "Instruction");

    ui_Relax_begin(screen, &(ui_relax_activity_t){ .instruction = s_text, .start = start, .tick = tick, .waits = true });
}

const ui_screen_t ui_RelaxSpiralScreen = {
    .name = "RelaxSpiralScreen",
    .create = create,
};
