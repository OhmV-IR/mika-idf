/* No Figma frames. Laid out like the date screens, ui_DateScreens.c */
#include "../ui.h"

#define SHORTEST   5   /* Seconds */
#define MOST_HOURS 24  /* The longest time is this many hours and nothing more */
#define LONGEST    (MOST_HOURS * 60 * 60)

#define BOX_MIDDLE 174  /* Of the number picker, which is left of the middle of the screen */
#define TEXT_HIGH  46   /* The text layers of the numbers */

/* Kept while another step is open, for when the user comes back */
static int s_hours, s_minutes = 15, s_seconds;
static void (*s_next)(uint32_t seconds);

static lv_obj_t * s_header;  /* The time. Valid only while one of the screens is open */

static void show_time(void)
{
    const bool longest = s_hours == MOST_HOURS;
    lv_label_set_text_fmt(s_header, "%d:%02d:%02d", s_hours, longest ? 0 : s_minutes, longest ? 0 : s_seconds);
}

/* A label whose middle stays at x, however long its text */
static lv_obj_t * add_centred(lv_obj_t * screen, lv_style_t * style, lv_coord_t x, lv_coord_t y, lv_coord_t height)
{
    lv_obj_t * label = ui_add_text(screen, style, "", 0, y, LV_SIZE_CONTENT, height);
    lv_obj_align(lv_obj_get_parent(label), LV_ALIGN_TOP_MID, (lv_coord_t)(x - LV_HOR_RES / 2), y);
    return label;
}

static void create_step(lv_obj_t * screen, const char * step, int min, int max, int value, void (*changed)(int),
                        void (*tapped)(int))
{
    s_header = add_centred(screen, &ui_style_text_digits, LV_HOR_RES / 2, 30, TEXT_HIGH);
    show_time();
    lv_label_set_text(add_centred(screen, &ui_style_text_step, BOX_MIDDLE, 118, 36), step);
    ui_NumberPicker_create(screen, &(ui_number_picker_t){
        .min = min, .max = max, .value = value, .leading_zeros = true,
        .x = {40.375f, 93, 152, 219, 292.125f}, .y = 166, .height = TEXT_HIGH,
        .changed = changed, .tapped = tapped,
    });
}

/* The screen may be closed when this returns */
static void finish(void)
{
    const int seconds = s_hours == MOST_HOURS ? LONGEST : s_hours * 3600 + s_minutes * 60 + s_seconds;
    if(s_next) s_next((uint32_t)seconds);
}

/* ---- Hours ---- */
static void on_hours(int hours)
{
    s_hours = hours;
    show_time();
}

static void from_hours(int hours)
{
    s_hours = hours;
    if(hours == MOST_HOURS) finish();
    else ui_open(&ui_TimerMinutesScreen);
}

static bool swipe_hours(lv_dir_t direction)
{
    if(direction != LV_DIR_LEFT) return false;
    from_hours(s_hours);
    return true;
}

static void create_hours(lv_obj_t * screen)
{
    create_step(screen, "Hours", 0, MOST_HOURS, s_hours, on_hours, from_hours);
}

/* ---- Minutes ---- */
static void on_minutes(int minutes)
{
    s_minutes = minutes;
    show_time();
}

static void from_minutes(int minutes)
{
    s_minutes = minutes;
    ui_open(&ui_TimerSecondsScreen);
}

static bool swipe_minutes(lv_dir_t direction)
{
    if(direction != LV_DIR_LEFT) return false;
    from_minutes(s_minutes);
    return true;
}

static void create_minutes(lv_obj_t * screen)
{
    create_step(screen, "Minutes", 0, 59, s_minutes, on_minutes, from_minutes);
}

/* ---- Seconds ---- */
static void on_seconds(int seconds)
{
    s_seconds = seconds;
    show_time();
}

static void from_seconds(int seconds)
{
    s_seconds = seconds;
    finish();
}

static bool swipe_seconds(lv_dir_t direction)
{
    if(direction != LV_DIR_LEFT) return false;
    from_seconds(s_seconds);
    return true;
}

static void create_seconds(lv_obj_t * screen)
{
    const int min = s_hours == 0 && s_minutes == 0 ? SHORTEST : 0;
    s_seconds = LV_CLAMP(min, s_seconds, 59);
    create_step(screen, "Seconds", min, 59, s_seconds, on_seconds, from_seconds);
}

void ui_TimerCustom_open(uint32_t seconds, void (*next)(uint32_t seconds))
{
    if(ui_is_open(&ui_TimerHoursScreen) || ui_is_open(&ui_TimerMinutesScreen) || ui_is_open(&ui_TimerSecondsScreen)) {
        return;
    }
    const int total = (int)LV_CLAMP(SHORTEST, seconds, LONGEST);
    s_hours = total / 3600;
    s_minutes = total / 60 % 60;
    s_seconds = total % 60;
    s_next = next;
    ui_open(&ui_TimerHoursScreen);
}

const ui_screen_t ui_TimerHoursScreen = {
    .name = "TimerHoursScreen",
    .create = create_hours,
    .swipe = swipe_hours,
};

const ui_screen_t ui_TimerMinutesScreen = {
    .name = "TimerMinutesScreen",
    .create = create_minutes,
    .swipe = swipe_minutes,
};

const ui_screen_t ui_TimerSecondsScreen = {
    .name = "TimerSecondsScreen",
    .create = create_seconds,
    .swipe = swipe_seconds,
};
