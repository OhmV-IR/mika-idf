/* Figma 58768:963 (year), 58768:931 (month), 58768:947 (day) */
#include "../ui.h"

#include "../ui_date.h"

#define BOX_MIDDLE 174  /* Of the number pickers, which is left of the middle of the screen */
#define TEXT_HIGH  46   /* The text layers of the numbers */

/* Kept while another step is open, for when the user comes back */
static int s_year = 2026, s_month = 12, s_day = 26;  /* As in Figma, for a screenshot of the device */
static void (*s_next)(int year, int month, int day);
static int s_first_year = UI_DATE_FIRST_YEAR;

static lv_obj_t * s_header;  /* The date as far as it is chosen. Valid only while one of the screens is open */

#ifdef UI_SIM
void ui_DateScreens_use_first_year(int year)
{
    s_first_year = year ? year : UI_DATE_FIRST_YEAR;
}
#endif

/* A label whose middle stays at x, however long its text */
static lv_obj_t * add_centred(lv_obj_t * screen, lv_style_t * style, lv_coord_t x, lv_coord_t y, lv_coord_t height,
                              const char * layer)
{
    lv_obj_t * label = ui_add_text(screen, style, "", 0, y, LV_SIZE_CONTENT, height);
    lv_obj_align(lv_obj_get_parent(label), LV_ALIGN_TOP_MID, (lv_coord_t)(x - LV_HOR_RES / 2), y);
    UI_NAME(lv_obj_get_parent(label), layer);
    LV_UNUSED(layer);
    return label;
}

static void add_texts(lv_obj_t * screen, const char * step)
{
    UI_NAME(screen, "Background");
    s_header = add_centred(screen, &ui_style_text_digits, LV_HOR_RES / 2, 30, 46, "DateValue");
    lv_label_set_text(add_centred(screen, &ui_style_text_step, BOX_MIDDLE, 118, 36, "StepTitle"), step);
}

static void name_options(lv_obj_t * picker, const char * const * names, int first, int count)
{
#ifdef UI_SIM
    for(int i = 0; i < count; i++) UI_NAME(lv_obj_get_child(picker, first + i), names[i]);
    UI_NAME(lv_obj_get_child(picker, -1), "SelectionBox");
#else
    LV_UNUSED(picker);
    LV_UNUSED(names);
    LV_UNUSED(first);
    LV_UNUSED(count);
#endif
}

/* ---- Year ---- */
static void on_year(int year)
{
    s_year = year;
    lv_label_set_text_fmt(s_header, "%d", s_year);
}

static void from_year(int year)
{
    s_year = year;
    ui_open(&ui_DateMonthScreen);
}

static bool swipe_year(lv_dir_t direction)
{
    if(direction != LV_DIR_LEFT) return false;
    from_year(s_year);
    return true;
}

static void create_year(lv_obj_t * screen)
{
    add_texts(screen, "Year");
    on_year(s_year);
    lv_obj_t * picker = ui_NumberPicker_create(screen, &(ui_number_picker_t){
        .min = s_first_year, .max = UI_DATE_LAST_YEAR, .value = s_year, .wide = true,
        .height = TEXT_HIGH, .y = 162, .changed = on_year, .tapped = from_year,
    });
    static const char * const NAMES[] = {"YearOption1", "YearOption2", "YearOption3"};
    name_options(picker, NAMES, 1, 3);
}

/* ---- Month ---- */
static void on_month(int month)
{
    s_month = month;
    lv_label_set_text_fmt(s_header, "%s %d", ui_month_name(s_month), s_year);
}

static void from_month(int month)
{
    s_month = month;
    ui_open(&ui_DateDayScreen);
}

static bool swipe_month(lv_dir_t direction)
{
    if(direction != LV_DIR_LEFT) return false;
    from_month(s_month);
    return true;
}

/* Month and day have the numbers where the minute picker has them, but the first one is in the middle of its place */
static lv_obj_t * add_picker(lv_obj_t * screen, int max, int value, void (*changed)(int), void (*tapped)(int))
{
    return ui_NumberPicker_create(screen, &(ui_number_picker_t){
        .min = 1, .max = max, .value = value, .leading_zeros = true,
        .x = {40.375f, 93, 152, 219, 292.125f}, .y = 166, .height = TEXT_HIGH,
        .changed = changed, .tapped = tapped,
    });
}

static void create_month(lv_obj_t * screen)
{
    add_texts(screen, "Month");
    on_month(s_month);
    static const char * const NAMES[] = {"MonthOption1", "MonthOption2", "MonthOption3", "MonthOption4", "MonthOption5"};
    name_options(add_picker(screen, 12, s_month, on_month, from_month), NAMES, 0, UI_NUMBER_PICKER_SHOWN);
}

/* ---- Day ---- */
static void on_day(int day)
{
    s_day = day;
    lv_label_set_text_fmt(s_header, "%d %s %d", s_day, ui_month_name(s_month), s_year);
}

/* The screen may be closed when this returns */
static void from_day(int day)
{
    s_day = day;
    if(s_next) s_next(s_year, s_month, day);
}

static bool swipe_day(lv_dir_t direction)
{
    if(direction != LV_DIR_LEFT) return false;
    from_day(s_day);
    return true;
}

static void create_day(lv_obj_t * screen)
{
    add_texts(screen, "Day");
    const int days = ui_days_in_month(s_year, s_month);
    on_day(LV_CLAMP(1, s_day, days));  /* The month may have changed to a shorter one */
    static const char * const NAMES[] = {"DayOption1", "DayOption2", "DayOption3", "DayOption4", "DayOption5"};
    name_options(add_picker(screen, days, s_day, on_day, from_day), NAMES, 0, UI_NUMBER_PICKER_SHOWN);
}

void ui_Date_open(int year, int month, int day, void (*next)(int year, int month, int day))
{
    if(ui_is_open(&ui_DateYearScreen) || ui_is_open(&ui_DateMonthScreen) || ui_is_open(&ui_DateDayScreen)) return;
    s_year = LV_CLAMP(UI_DATE_FIRST_YEAR, year, UI_DATE_LAST_YEAR);
    s_month = LV_CLAMP(1, month, 12);
    s_day = LV_CLAMP(1, day, ui_days_in_month(s_year, s_month));
    s_next = next;
    ui_open(&ui_DateYearScreen);
}

const ui_screen_t ui_DateYearScreen = {
    .name = "DateYearScreen",
    .create = create_year,
    .swipe = swipe_year,
};

const ui_screen_t ui_DateMonthScreen = {
    .name = "DateMonthScreen",
    .create = create_month,
    .swipe = swipe_month,
};

const ui_screen_t ui_DateDayScreen = {
    .name = "DateDayScreen",
    .create = create_day,
    .swipe = swipe_day,
};
