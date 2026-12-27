#include "../ui.h"
#include "../ui_date.h"

#define DAYS      7
#define FIRST_Y   71
#define LINE      34  /* Of the names, as tall as their font */
#define FACE_SIZE 33

static const struct {
    const char * name;
    lv_coord_t x, y;  /* Of the face. Those of the design are not on a straight line */
    const char * fill_layer, * face_layer, * missed_layer;
} WEEK[DAYS] = {
    {"Monday", 210, 69, "MoodFill1", "MoodFace1", "MissedRing1"},
    {"Tuesday", 213, 106, "MoodFill2", "MoodFace2", "MissedRing2"},
    {"Wednesday", 231, 143, "MoodFill3", "MoodFace3", "MissedRing3"},
    {"Thursday", 214, 177, "MoodFill4", "MoodFace4", "MissedRing4"},
    {"Friday", 198, 213, "MoodFill5", "MoodFace5", "MissedRing5"},
    {"Saturday", 226, 242, "MoodFill6", "MoodFace6", "MissedRing6"},
    {"Sunday", 200, 271, "MoodFill7", "MoodFace7", "MissedRing7"},
};

static int s_weeks_ago;

/* Valid only while the screen is open */
static lv_obj_t * s_screen;
static ui_mood_week_t s_week;  /* What it shows */

static void go_back_a_week(void)
{
    if(!s_week.earlier) return;
    s_weeks_ago++;
    ui_MoodChartScreen_refresh();
}

static void on_earlier(lv_event_t * e)
{
    LV_UNUSED(e);
    go_back_a_week();
}

static void on_today(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_MoodPickerScreen);
}

/* ---- The marks ---- */
static lv_obj_t * add_plain(lv_obj_t * parent, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, height);
    return obj;
}

static lv_obj_t * add_round(lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height, lv_color_t color)
{
    lv_obj_t * obj = add_plain(s_screen, x, y, width, height);
    lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(obj, color, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    return obj;
}

static lv_obj_t * add_picture(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y, lv_color_t color)
{
    lv_obj_t * picture = lv_img_create(s_screen);
    lv_img_set_src(picture, image);
    lv_obj_set_pos(picture, x, y);
    lv_obj_set_style_img_recolor(picture, color, 0);
    lv_obj_set_style_img_recolor_opa(picture, LV_OPA_COVER, 0);
    return picture;
}

/* Figma 123:261 and 123:258, and so on for each day */
static void add_face(int day, ui_mood_t mood)
{
    const lv_color_t color = mood == UI_MOOD_SAD       ? ui_colors.mood_sad
                             : mood == UI_MOOD_NEUTRAL ? ui_colors.mood_neutral
                                                       : ui_colors.mood_happy;
    const lv_img_dsc_t * image = mood == UI_MOOD_SAD       ? &ui_img_mood_sad_33
                                 : mood == UI_MOOD_NEUTRAL ? &ui_img_mood_neutral_33
                                                           : &ui_img_mood_happy_33;
    lv_obj_t * fill = add_round((lv_coord_t)(WEEK[day].x + 1), (lv_coord_t)(WEEK[day].y + 1), FACE_SIZE - 2, FACE_SIZE - 2, color);
    UI_NAME(fill, WEEK[day].fill_layer);
    lv_obj_t * face = add_picture(image, WEEK[day].x, WEEK[day].y, ui_colors.icon);
    UI_NAME(face, WEEK[day].face_layer);
    LV_UNUSED(fill);
    LV_UNUSED(face);
}

/* Figma 58774:914, 58774:915 and 58774:916 */
static void add_plus(int day)
{
    const lv_coord_t x = (lv_coord_t)(WEEK[day].x + 2), y = (lv_coord_t)(WEEK[day].y + 2);
    lv_obj_t * ring = add_round(x, y, 29, 29, ui_colors.accent_soft);
    lv_obj_set_style_border_width(ring, 3, 0);
    lv_obj_set_style_border_color(ring, ui_colors.text_blue, 0);
    UI_NAME(ring, "TodayRing");
    lv_obj_t * across = add_round((lv_coord_t)(x + 8), (lv_coord_t)(y + 13), 13, 3, ui_colors.text_blue);
    UI_NAME(across, "PlusAcross");
    lv_obj_t * down = add_round((lv_coord_t)(x + 13), (lv_coord_t)(y + 8), 3, 13, ui_colors.text_blue);
    UI_NAME(down, "PlusDown");
    LV_UNUSED(across);
    LV_UNUSED(down);
}

/* Figma 58774:913 */
static void add_missed(int day)
{
    lv_obj_t * ring = add_picture(&ui_img_mood_missed, (lv_coord_t)(WEEK[day].x + 2), (lv_coord_t)(WEEK[day].y + 2), ui_colors.accent);
    UI_NAME(ring, WEEK[day].missed_layer);
    LV_UNUSED(ring);
}

/* ---- The texts ---- */
static void center(lv_obj_t * label, lv_coord_t width)
{
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
}

/* The names from this day up to the one before `end`, one on a line */
static void set_names(lv_obj_t * label, int day, int end)
{
    lv_label_set_text(label, "");
    for(; day < end; day++) {
        lv_label_ins_text(label, LV_LABEL_POS_LAST, WEEK[day].name);
        if(day + 1 < end) lv_label_ins_text(label, LV_LABEL_POS_LAST, "\n");
    }
    center(label, 174);
}

/* Figma 58774:898. Two labels, because the days in the future have another colour */
static void add_names(void)
{
    lv_obj_t * begun = ui_add_text(s_screen, &ui_style_text_title, "", 53, FIRST_Y, 174, 187);
    lv_obj_t * box = lv_obj_get_parent(begun);
    UI_NAME(box, "DayNames");
    lv_obj_add_style(begun, &ui_style_text_black, 0);
    set_names(begun, 0, s_week.days);

    if(s_week.days < DAYS) {
        lv_obj_t * future = lv_label_create(box);
        lv_obj_add_style(future, &ui_style_text_title, 0);
        lv_obj_set_style_text_color(future, ui_colors.accent, 0);
        set_names(future, s_week.days, DAYS);
        lv_obj_set_y(future, (lv_coord_t)(LINE * s_week.days));
    }
}

/* Figma 58774:961 */
static void add_dates(void)
{
    lv_obj_t * dates = lv_label_create(s_screen);
    lv_obj_add_style(dates, &ui_style_text_label, 0);
    lv_obj_set_style_text_font(dates, &ui_font_mogra_15, 0);
    if(s_week.first.month == s_week.last.month) {
        lv_label_set_text_fmt(dates, "%s %d to %d", ui_month_name(s_week.first.month), s_week.first.day, s_week.last.day);
    }
    else {
        lv_label_set_text_fmt(dates, "%s %d to %s %d", ui_month_name(s_week.first.month), s_week.first.day,
                              ui_month_name(s_week.last.month), s_week.last.day);
    }
    lv_obj_set_pos(dates, 80, 46);
    center(dates, 200);
    UI_NAME(dates, "WeekDates");
}

/* Figma 58774:917 and 58774:918 */
static void add_earlier(void)
{
    lv_obj_t * button = add_round(126, 314, 108, 30, ui_colors.accent_soft);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(button, 5);  /* Up to Sunday */
    lv_obj_set_style_bg_color(button, ui_colors.accent_mid, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, on_earlier, LV_EVENT_CLICKED, NULL);
    UI_NAME(button, "EarlierButton");

    lv_obj_t * label = lv_label_create(button);
    lv_obj_add_style(label, &ui_style_text_label, 0);
    lv_obj_add_style(label, &ui_style_text_black, 0);
    lv_obj_set_style_text_font(label, &ui_font_mogra_15, 0);
    lv_label_set_text_static(label, "Earlier");
    lv_obj_set_pos(label, 0, 6);
    center(label, 108);
    UI_NAME(label, "EarlierLabel");
}

/* ---- The screen ---- */
static void draw(void)
{
    lv_obj_clean(s_screen);

    /* Figma 123:257 */
    lv_obj_t * title = lv_label_create(s_screen);
    lv_obj_add_style(title, &ui_style_text_title, 0);
    lv_label_set_text_static(title, "Chart");
    lv_obj_set_pos(title, 99, 16);
    lv_obj_set_height(title, 61);
    center(title, 172);
    UI_NAME(title, "ScreenTitle");

    add_names();
    for(int i = 0; i < s_week.days; i++) {
        if(s_week.moods[i] != UI_MOOD_NONE) add_face(i, s_week.moods[i]);
        else if(s_week.present && i == s_week.days - 1) add_plus(i);
        else add_missed(i);
    }
    if(s_week.present) {  /* The whole line of today takes a tap */
        lv_obj_t * today = add_plain(s_screen, 53, (lv_coord_t)(FIRST_Y + LINE * (s_week.days - 1)), 215, LINE);
        lv_obj_add_flag(today, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(today, 8);
        lv_obj_add_event_cb(today, on_today, LV_EVENT_CLICKED, NULL);
    }
    else if(s_week.days > 0) add_dates();
    if(s_week.earlier) add_earlier();
}

static void get_week(ui_mood_week_t * week)
{
    lv_memset_00(week, sizeof(*week));
    if(!ui_event_mood_week(s_weeks_ago, week)) {
        s_weeks_ago = 0;  /* That week is gone, because the moods were cleared or the clock was changed */
        if(!ui_event_mood_week(0, week)) lv_memset_00(week, sizeof(*week));
    }
}

static bool is_shown(const ui_mood_week_t * week)
{
    for(int i = 0; i < DAYS; i++) {
        if(week->moods[i] != s_week.moods[i]) return false;
    }
    return week->days == s_week.days && week->present == s_week.present && week->earlier == s_week.earlier &&
           week->first.month == s_week.first.month && week->first.day == s_week.first.day;
}

void ui_MoodChartScreen_refresh(void)
{
    if(!ui_is_open(&ui_MoodChartScreen)) return;
    ui_mood_week_t week;
    get_week(&week);
    if(is_shown(&week)) return;  /* Usually, because this is called every minute */
    s_week = week;
    draw();
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_screen = screen;
    s_weeks_ago = 0;
    get_week(&s_week);
    draw();
}

static bool swipe(lv_dir_t direction)
{
    if(direction == LV_DIR_LEFT) {
        go_back_a_week();
        return true;
    }
    if(direction != LV_DIR_RIGHT || s_weeks_ago == 0) return false;
    s_weeks_ago--;
    ui_MoodChartScreen_refresh();
    return true;
}

const ui_screen_t ui_MoodChartScreen = {
    .name = "MoodChartScreen",
    .create = create,
    .swipe = swipe,
};
