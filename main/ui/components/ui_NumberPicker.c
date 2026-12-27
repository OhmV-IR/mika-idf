#include "../ui.h"

#include <math.h>
#include <string.h>

/* Positions along the row are counted in numbers, in steps of 1/256. Position 0 has min in the box, UNIT has min + 1 */
#define UNIT        256

#define BESIDE      2    /* Numbers to see on each side of the box */
#define NUMBERS     (UI_NUMBER_PICKER_SHOWN + 1)  /* While they move, a sixth comes in on the right */
#define PLACES      (UI_NUMBER_PICKER_SHOWN + 2)  /* One more on each side, outside the screen */

#define BOX_WIDTH   60
#define BOX_HEIGHT  59
#define BOX_BORDER  3
#define BOX_ABOVE   3    /* The box starts this far above the middle text layer */
#define REACH       50   /* A drag can start this far above or below the box */
#define TEXT_TOP    (REACH + BOX_ABOVE)
#define WIDE_BOX    104
#define WIDE_LOWER  4    /* How much lower the wide box is, compared with the numbers */
#define HEIGHT      37   /* Of the text layers on the hour and minute frames */

#define TAP_PX      10   /* A finger that moves less than this taps */
#define COAST_MS    250  /* After letting go, the numbers go as far as they would in this time at the same speed */
#define MAX_SPEED   (40 * UNIT)  /* Per second */
#define MIN_TIME_MS 200
#define MAX_TIME_MS 700

typedef struct {
    int min, count;
    int beside;                   /* The most numbers that a tap moves by */
    bool leading_zeros;
    void (*changed)(int value);
    void (*tapped)(int value);

    lv_obj_t * area;
    lv_obj_t * numbers[NUMBERS];
    char text[NUMBERS][8];
    lv_coord_t width[NUMBERS];    /* Of the text */
    lv_coord_t center[PLACES];    /* Where the middle of a number is. Not evenly spaced in Figma */

    int32_t position;
    int32_t first;                /* What numbers[0] shows, counted like the position but in whole numbers */
    int value;

    /* The current touch */
    lv_point_t start;
    bool dragging;
    int32_t grabbed;              /* The position under the finger, which stays there */
    int32_t speed;                /* In positions per second */
    uint32_t moved_time;
} picker_t;

/* ---- Positions ---- */
static int32_t round_down(int32_t position)
{
    return (position >= 0 ? position : position - UNIT + 1) / UNIT;
}

static int32_t nearest(int32_t position)
{
    return round_down(position + UNIT / 2);
}

static int32_t wrap(int32_t number, int32_t count)
{
    number %= count;
    return number < 0 ? number + count : number;
}

/* Where something is on the screen that is this far from the box, and the other way around */
static lv_coord_t to_x(const picker_t * p, int32_t distance)
{
    const int32_t from_left = distance + (BESIDE + 1) * UNIT;
    const int32_t i = LV_CLAMP(0, from_left / UNIT, PLACES - 2);
    return (lv_coord_t)(p->center[i] + (p->center[i + 1] - p->center[i]) * (from_left - i * UNIT) / UNIT);
}

static int32_t to_distance(const picker_t * p, lv_coord_t x)
{
    int32_t i = 0;
    while(i < PLACES - 2 && x >= p->center[i + 1]) i++;
    return (i - BESIDE - 1) * UNIT + (x - p->center[i]) * UNIT / (p->center[i + 1] - p->center[i]);
}

/* ---- Showing ---- */
static void write_number(const picker_t * p, char * text, size_t size, int number)
{
    lv_snprintf(text, size, p->leading_zeros ? "%02d" : "%d", number);
}

static lv_coord_t width_of(const char * text)
{
    return lv_txt_get_width(text, (uint32_t)strlen(text), &ui_font_mogra_38, 0, LV_TEXT_FLAG_NONE);
}

static void write_numbers(picker_t * p, int32_t first)
{
    p->first = first;
    for(int i = 0; i < NUMBERS; i++) {
        lv_obj_t * label = lv_obj_get_child(p->numbers[i], 0);
        write_number(p, p->text[i], sizeof(p->text[i]), p->min + (int)wrap(first + i, p->count));
        lv_label_set_text_static(label, p->text[i]);
        p->width[i] = width_of(p->text[i]);
    }
}

static void show(picker_t * p, int32_t position)
{
    p->position = position;
    const int32_t first = round_down(position) - BESIDE;
    if(first != p->first) write_numbers(p, first);
    for(int i = 0; i < NUMBERS; i++) {
        const int32_t distance = (first + i) * UNIT - position;
        const lv_coord_t lower = nearest(distance) == -1 ? 1 : 0;  /* As in Figma */
        lv_obj_set_pos(p->numbers[i], (lv_coord_t)(to_x(p, distance) - p->width[i] / 2), (lv_coord_t)(TEXT_TOP + lower));
    }
    /* LVGL itself would not redraw the part of a label that is outside its Figma box */
    lv_area_t row;
    lv_obj_get_coords(p->area, &row);
    row.y1 = (lv_coord_t)(row.y1 + REACH);
    row.y2 = (lv_coord_t)(row.y2 - REACH);
    lv_obj_invalidate_area(p->area, &row);
}

static int value_of(const picker_t * p, int32_t number)
{
    return p->min + (int)wrap(number, p->count);
}

/* Not done for the numbers that pass while they move by themselves, because the user may leave the screen before they stop */
static void choose(picker_t * p, int32_t number)
{
    const int value = value_of(p, number);
    if(value == p->value) return;
    p->value = value;
    if(p->changed) p->changed(value);
}

static void on_move(void * var, int32_t position)
{
    show(var, position);
}

static void move_to(picker_t * p, int32_t number, uint32_t time)
{
    const int32_t position = number * UNIT;
    choose(p, number);
    if(position == p->position) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, p);
    lv_anim_set_exec_cb(&a, on_move);
    lv_anim_set_values(&a, p->position, position);
    lv_anim_set_time(&a, time);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

/* ---- Touch ---- */
static void grab(picker_t * p, const lv_point_t * point)
{
    p->dragging = true;
    p->grabbed = p->position + to_distance(p, point->x);
    p->speed = 0;
    p->moved_time = lv_tick_get();
}

static void press(picker_t * p, const lv_point_t * point)
{
    lv_anim_del(p, on_move);
    p->position = wrap(p->position, p->count * UNIT);
    p->start = *point;
    p->dragging = false;
    const int32_t number = nearest(p->position);
    if(p->position % UNIT == 0 && value_of(p, number) == p->value) return;
    grab(p, point);  /* Touching numbers that move stops them, and is no tap */
    choose(p, number);
}

static void drag(picker_t * p, const lv_point_t * point)
{
    if(!p->dragging) {
        if(LV_ABS(point->x - p->start.x) >= TAP_PX || LV_ABS(point->y - p->start.y) >= TAP_PX) grab(p, point);
        return;
    }
    const uint32_t elapsed = lv_tick_elaps(p->moved_time);
    if(elapsed == 0) return;
    const int32_t position = p->grabbed - to_distance(p, point->x);
    const int32_t speed = LV_CLAMP(-MAX_SPEED, (position - p->position) * 1000 / (int32_t)elapsed, MAX_SPEED);
    p->speed = (p->speed + speed) / 2;  /* Evens out the steps of the touch panel. Holding still brings it to 0 */
    p->moved_time = lv_tick_get();
    if(position == p->position) return;
    show(p, position);
    choose(p, nearest(position));
}

/* Goes on at the speed of the finger, slows down and stops with a number in the box */
static void let_go(picker_t * p, int32_t speed)
{
    const int32_t number = nearest(p->position + speed * COAST_MS / 1000);
    /* The animation starts 2.64 times as fast as its average */
    const int32_t time = speed == 0 ? 0 : LV_ABS(number * UNIT - p->position) * 2640 / LV_ABS(speed);
    move_to(p, number, (uint32_t)LV_CLAMP(MIN_TIME_MS, time, MAX_TIME_MS));
}

/* The picker may be deleted when this returns */
static void tap(picker_t * p, const lv_point_t * point)
{
    const int32_t beside = LV_CLAMP(-p->beside, nearest(to_distance(p, point->x)), p->beside);
    if(beside != 0) move_to(p, nearest(p->position) + beside, MIN_TIME_MS + COAST_MS);
    else if(p->tapped) p->tapped(p->value);
}

static void on_event(lv_event_t * e)
{
    picker_t * p = lv_event_get_user_data(e);
    const lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_DELETE) {
        lv_anim_del(p, on_move);
        lv_mem_free(p);
        return;
    }
    if(code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;

    lv_point_t point;
    lv_indev_get_point(lv_indev_get_act(), &point);
    if(code == LV_EVENT_PRESSED) press(p, &point);
    else if(code == LV_EVENT_PRESSING) drag(p, &point);
    else if(p->dragging) let_go(p, code == LV_EVENT_RELEASED ? p->speed : 0);
    else if(code == LV_EVENT_RELEASED) tap(p, &point);
}

/* ---- Creating ---- */
static lv_obj_t * add_box(lv_obj_t * parent, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, width, height);
    return box;
}

lv_obj_t * ui_NumberPicker_create(lv_obj_t * parent, const ui_number_picker_t * picker)
{
    static const lv_coord_t WIDTHS[NUMBERS] = {102, 23, 24, 30, 28, 28};  /* Of the text layers in Figma */
    lv_obj_t * area = add_box(parent, 0, (lv_coord_t)lroundf(picker->y) - TEXT_TOP, LV_HOR_RES, BOX_HEIGHT + 2 * REACH);
    picker_t * p = lv_mem_alloc(sizeof(*p));
    LV_ASSERT_MALLOC(p);
    if(!p) return area;
    lv_memset_00(p, sizeof(*p));
    p->min = picker->min;
    p->count = LV_MAX(picker->max - picker->min, 0) + 1;
    p->leading_zeros = picker->leading_zeros;
    p->changed = picker->changed;
    p->tapped = picker->tapped;
    p->area = area;

    p->beside = picker->wide ? 1 : BESIDE;
    if(picker->wide) {
        /* Three as on DateYearScreen in Figma, and the rest far enough out not to show */
        static const lv_coord_t CENTERS[PLACES] = {-176, -66, 64, 174, 284, 414, 524};
        lv_memcpy(p->center, CENTERS, sizeof(CENTERS));
    }
    else {
        p->center[0] = -30;
        p->center[PLACES - 1] = LV_HOR_RES + 30;
        for(int i = 0; i < UI_NUMBER_PICKER_SHOWN; i++) {
            char text[8];
            write_number(p, text, sizeof(text), i + 1);  /* What the text layer in Figma holds */
            p->center[i + 1] = (lv_coord_t)(lroundf(picker->x[i]) + width_of(text) / 2);
        }
    }

    /* The text is taller than its Figma box, so each label sits in an object of the box's size */
    for(int i = 0; i < NUMBERS; i++) {
        p->numbers[i] = add_box(area, 0, TEXT_TOP, WIDTHS[i], picker->height ? picker->height : HEIGHT);
        lv_obj_add_flag(p->numbers[i], LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        lv_obj_t * label = lv_label_create(p->numbers[i]);
        lv_obj_add_style(label, &ui_style_text_digits, 0);
        lv_obj_add_style(label, &ui_style_text_black, 0);
    }

    const lv_coord_t box_width = picker->wide ? WIDE_BOX : BOX_WIDTH;
    lv_obj_t * box = add_box(area, (lv_coord_t)(p->center[BESIDE + 1] - box_width / 2),
                             picker->wide ? REACH + WIDE_LOWER : REACH, box_width, BOX_HEIGHT);
    lv_obj_set_style_border_width(box, BOX_BORDER, 0);
    lv_obj_set_style_border_color(box, ui_colors.accent, 0);
    lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);

    p->value = LV_CLAMP(p->min, picker->value, p->min + p->count - 1);
    p->first = INT32_MIN;
    show(p, (p->value - p->min) * UNIT);
    /* As the text layers in Figma, which are wide enough for two digits where they hold those */
    for(int i = 0; i < NUMBERS; i++) {
        lv_obj_set_width(p->numbers[i], picker->height ? p->width[i] : LV_MAX(WIDTHS[i], p->width[i]));
    }

    lv_obj_add_flag(area, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(area, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(area, on_event, LV_EVENT_ALL, p);
    return area;
}
