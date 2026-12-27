#include "../ui.h"

#define COUNT      10
#define TEXT       40   /* The height of a line of ui_style_text_instruction */
#define MARK       48   /* The circle behind a number that was found */
#define TAP_RADIUS 31   /* A number is found with a tap this near to its middle, which is 62 px across, or 8 mm */
#define FADE_MS    400
#define MARK_PALE  46   /* 18% */

/* The middle of each number, from 1 to 10 */
static lv_point_t s_places[COUNT];

/* Valid only while the screen is open, and the numbers only until all are found */
static lv_obj_t * s_screen, * s_instruction;
static lv_obj_t * s_numbers[COUNT], * s_marks[COUNT];
static int s_found;  /* So many, so this is also the index of the one to find next */

/* ---- Where the numbers are ---- */
#ifdef UI_SIM
static const lv_point_t * s_fixed;

void ui_RelaxNumbersScreen_set_places(const lv_point_t * places)
{
    s_fixed = places;
}
#endif

static uint32_t s_chance;  /* Never 0 once choose_places has begun */

/* From 0 to most. Not lv_rand, which gives the same after every start of the device */
static lv_coord_t random_up_to(uint32_t most)
{
    s_chance ^= s_chance << 13;
    s_chance ^= s_chance >> 17;
    s_chance ^= s_chance << 5;
    return (lv_coord_t)(s_chance % (most + 1));
}

static bool is_near(const lv_point_t * a, const lv_point_t * b, int distance)
{
    const int x = a->x - b->x, y = a->y - b->y;
    return x * x + y * y < distance * distance;
}

/* Whether all that can be tapped for a number here is in the round area, and beside RelaxControls and the numbers before */
static bool is_free(const lv_point_t * place, int numbers)
{
    static const lv_point_t MIDDLE = { 180, 180 };
    if(!is_near(place, &MIDDLE, 180 - TAP_RADIUS)) return false;
    if(place->x > 130 - TAP_RADIUS && place->x < 230 + TAP_RADIUS && place->y > 290 - TAP_RADIUS) return false;
    for(int i = 0; i < numbers; i++) {
        if(is_near(place, &s_places[i], 2 * TAP_RADIUS)) return false;
    }
    return true;
}

/* Each number goes to the first free place that chance finds. That takes about 80 tries for all of them. When the first
 * ones are so far apart that there is no room for the last, which is rare, all get another place */
static void choose_places(void)
{
    s_chance ^= lv_tick_get();  /* The ms at which the user gets here differs each time */
    if(s_chance == 0) s_chance = 1;
    int numbers = 0;
    for(int tries = 0; numbers < COUNT; tries++) {
        if(tries == 500) tries = numbers = 0;
        const lv_point_t place = { random_up_to(360), random_up_to(360) };
        if(is_free(&place, numbers)) s_places[numbers++] = place;
    }
#ifdef UI_SIM
    if(s_fixed) lv_memcpy(s_places, s_fixed, sizeof(s_places));
#endif
}

/* The instruction could not be read on top of a number. Figma has none there */
static bool is_under_instruction(int i)
{
    static const lv_area_t LINES[] = { { 108, 138, 246, 168 }, { 69, 180, 287, 212 } };
    const int half = i == COUNT - 1 ? 16 : 10;  /* Of the width of the digits */
    const lv_point_t * place = &s_places[i];
    for(int line = 0; line < 2; line++) {
        if(place->x + half >= LINES[line].x1 && place->x - half <= LINES[line].x2 &&
           place->y + 9 >= LINES[line].y1 && place->y - 15 <= LINES[line].y2) return true;
    }
    return false;
}

/* ---- What it shows ---- */
static lv_obj_t * add_text(const char * text, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * label = lv_label_create(s_screen);
    lv_obj_add_style(label, &ui_style_text_instruction, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(label, 1, 0);  /* Figma's lines are 41 px apart, and the font's 40 */
    lv_label_set_text_static(label, text);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    return label;
}

/* Puts the digits of a number in the middle of its place, in a box as large as in Figma */
static void place_number(int i, lv_coord_t width, lv_coord_t height)
{
    lv_obj_set_pos(s_numbers[i], (lv_coord_t)(s_places[i].x - width / 2), (lv_coord_t)(s_places[i].y - TEXT / 2));
    lv_obj_set_size(s_numbers[i], width, height);
}

static void set_mark_opa(void * mark, int32_t opa)
{
    lv_obj_set_style_bg_opa(mark, (lv_opa_t)opa, 0);
}

/* The gentle reaction: the numbers go, their circles turn pale, and the text comes */
static void show_done(void)
{
    for(int i = 0; i < COUNT; i++) {
        lv_obj_fade_out(s_numbers[i], FADE_MS, 0);
        lv_obj_del_delayed(s_numbers[i], FADE_MS);

        lv_anim_t anim;
        lv_anim_init(&anim);
        lv_anim_set_var(&anim, s_marks[i]);  /* Which also ends it with the screen */
        lv_anim_set_exec_cb(&anim, set_mark_opa);
        lv_anim_set_values(&anim, LV_OPA_COVER, MARK_PALE);
        lv_anim_set_time(&anim, FADE_MS);
        lv_anim_start(&anim);
    }

    /* Figma 58775:1100 */
    lv_obj_t * text = add_text("You found\nthem all! :D", 40, 139, 280, 117);
    lv_obj_add_style(text, &ui_style_text_black, 0);
    lv_obj_fade_in(text, FADE_MS, 0);
    UI_NAME(text, "Instruction");
}

/* A tap anywhere. Only the next number does something, so a wrong one is no mistake that is shown */
static void on_tap(lv_event_t * e)
{
    LV_UNUSED(e);
    lv_point_t finger;
    lv_indev_get_point(lv_indev_get_act(), &finger);
    if(s_found == COUNT || !is_near(&finger, &s_places[s_found], TAP_RADIUS)) return;

    static const char * const LAYERS[COUNT] = { "FoundMark1", "FoundMark2", "FoundMark3", "FoundMark4", "FoundMark5",
                                                "FoundMark6", "FoundMark7", "FoundMark8", "FoundMark9", "FoundMark10" };
    LV_UNUSED(LAYERS);
    lv_obj_clear_flag(s_marks[s_found], LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_color(s_numbers[s_found], ui_colors.background, 0);
    UI_NAME(s_marks[s_found], LAYERS[s_found]);
    if(++s_found < COUNT) return;
    show_done();
    ui_Relax_finish(true);
}

/* The instruction has gone */
static void start(void)
{
    lv_obj_del(s_instruction);
    for(int i = 0; i < COUNT; i++) {
        place_number(i, 60, 41);
        if(!lv_obj_has_flag(s_numbers[i], LV_OBJ_FLAG_HIDDEN)) continue;
        lv_obj_clear_flag(s_numbers[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_fade_in(s_numbers[i], FADE_MS, 0);
    }
}

static void create(lv_obj_t * screen)
{
    s_screen = screen;
    s_found = 0;
    choose_places();
    UI_NAME(screen, "Background");
    lv_obj_add_event_cb(screen, on_tap, LV_EVENT_CLICKED, NULL);

    static const char * const DIGITS[COUNT] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10" };
    static const char * const LAYERS[COUNT] = { "Number1", "Number2", "Number3", "Number4", "Number5",
                                                "Number6", "Number7", "Number8", "Number9", "Number10" };
    LV_UNUSED(LAYERS);
    for(int i = 0; i < COUNT; i++) {
        /* Figma 58775:1078, and the others named FoundMark */
        lv_obj_t * mark = lv_obj_create(screen);
        lv_obj_remove_style_all(mark);
        lv_obj_clear_flag(mark, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);  /* So that a tap reaches the screen */
        lv_obj_add_flag(mark, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_radius(mark, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(mark, ui_colors.text_blue, 0);
        lv_obj_set_style_bg_opa(mark, LV_OPA_COVER, 0);
        lv_obj_set_pos(mark, (lv_coord_t)(s_places[i].x - MARK / 2), (lv_coord_t)(s_places[i].y - MARK / 2));
        lv_obj_set_size(mark, MARK, MARK);
        s_marks[i] = mark;

        /* Figma 61:248, 58775:1067, and the others named Number */
        s_numbers[i] = add_text(DIGITS[i], 0, 0, 0, 0);
        place_number(i, i == COUNT - 1 ? 107 : 81, i == COUNT - 1 ? 53 : 64);
        if(is_under_instruction(i)) lv_obj_add_flag(s_numbers[i], LV_OBJ_FLAG_HIDDEN);
        UI_NAME(s_numbers[i], LAYERS[i]);
    }

    /* Figma 61:268 */
    s_instruction = add_text("Find the\nnumbers 1-10", 66, 137, 224, 117);
    lv_obj_add_style(s_instruction, &ui_style_text_black, 0);
    UI_NAME(s_instruction, "Instruction");

    ui_Relax_begin(screen, &(ui_relax_activity_t){ .instruction = s_instruction, .start = start, .waits = true });
}

const ui_screen_t ui_RelaxNumbersScreen = {
    .name = "RelaxNumbersScreen",
    .create = create,
};
