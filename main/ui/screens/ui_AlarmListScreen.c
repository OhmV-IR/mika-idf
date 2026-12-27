/* Figma: AlarmListScreen 58760:777, 58764:842, 58760:799 and 58760:806, and AlarmRow 58760:776, whose description says
 * how it behaves */
#include "../ui.h"

/* The list. Rows are whole between LIST_TOP and LIST_BOTTOM. Outside, they move to the right to stay inside the round
 * glass, as those of ui_SettingsList do. The title and the countdown need more room, so before the list scrolls the
 * first row is FIRST_ROW lower. */
#define LIST_TOP      56
#define LIST_BOTTOM   304
#define FIRST_ROW     16
#define PITCH         64
#define ROW_X         44
#define ROW_WIDTH     272
#define ROW_HEIGHT    56
#define MOST_SHIFT    64
#define ROWS_THAT_FIT 3   /* With the button below them */

/* Where Figma has things in a row */
#define TEXT_X        20
#define TIME_Y        4
#define DAYS_Y        32
#define TOUCH_WIDTH   96  /* Of the switch, at the end of the row */
#define SWITCH_X      196
#define SWITCH_Y      12
#define SWITCH_WIDTH  56
#define SWITCH_HEIGHT 32
#define SWITCH_BORDER 2   /* While it is off */
#define KNOB_SIZE     24
#define KNOB_IN       4   /* From the sides of the switch */

typedef enum { VIEW_EMPTY, VIEW_LIST, VIEW_NO_CLOCK } view_t;

/* The names that tools/ui_check and tools/bench know the rows by */
static const char * const ROW_NAMES[UI_ALARM_MAX] = {
    "AlarmRow",    "AlarmRow #2", "AlarmRow #3", "AlarmRow #4", "AlarmRow #5",
    "AlarmRow #6", "AlarmRow #7", "AlarmRow #8", "AlarmRow #9", "AlarmRow #10",
};

static bool s_24_hour;
static ui_alarm_item_t s_alarms[UI_ALARM_MAX];
static int s_count;

/* Valid only while the screen is open */
static lv_obj_t * s_screen;
static view_t s_view;
/* And these only while it shows the list */
static lv_obj_t * s_list, * s_next, * s_add;
static lv_obj_t * s_rows[UI_ALARM_MAX];
static int s_row_count;

/* Kept while the user chooses the time and days of an alarm on other screens */
static uint32_t s_editing;       /* The alarm that is changed. 0 for a new one */
static bool s_left_to_edit;
static lv_coord_t s_come_back;   /* Where the list was scrolled to */
static bool s_find;              /* Bring s_changed into view, once it is in the list */
static ui_alarm_t s_changed;

/* ---- What the user does ---- */
static void on_chosen(const ui_alarm_t * alarm)
{
    s_changed = *alarm;
    s_find = true;
    if(s_editing) ui_event_alarm_change(s_editing, alarm->hour, alarm->minute, alarm->days);
    else ui_event_alarm_add(alarm->hour, alarm->minute, alarm->days);
    ui_open(&ui_AlarmListScreen);  /* Closes every step */
}

static void on_add(lv_event_t * e)
{
    LV_UNUSED(e);
    if(s_count >= UI_ALARM_MAX) {
        ui_event_alarm_full();
        return;
    }
    s_editing = 0;
    s_left_to_edit = true;
    ui_Alarm_open(&(ui_alarm_t){ .hour = 7 }, on_chosen);
}

static void on_clock_settings(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_ClockSettingsScreen);
}

static const ui_alarm_item_t * alarm_of(const lv_event_t * e)
{
    return &s_alarms[(intptr_t)lv_event_get_user_data((lv_event_t *)e)];
}

static void on_row(lv_event_t * e)
{
    const ui_alarm_item_t * alarm = alarm_of(e);
    s_editing = alarm->id;
    s_left_to_edit = true;
    ui_Alarm_open(&alarm->at, on_chosen);
}

static void on_switch(lv_event_t * e)
{
    const ui_alarm_item_t * alarm = alarm_of(e);
    ui_event_alarm_turn(alarm->id, !alarm->on);  /* The switch moves when the alarm has changed */
}

static void on_hold(lv_event_t * e)
{
    ui_event_alarm_delete(alarm_of(e)->id);
}

/* ---- Rows ----
 * A row is one object that draws itself, and the place that takes the touches of the switch another, because all of them
 * share the 32 KB LVGL heap. */
static void draw_text(lv_draw_ctx_t * ctx, const lv_obj_t * row, const char * text, const lv_font_t * font,
                      lv_color_t color, lv_coord_t y)
{
    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.font = font;
    dsc.color = color;
    dsc.flag = LV_TEXT_FLAG_EXPAND;  /* One line */
    lv_area_t area;
    area.x1 = (lv_coord_t)(row->coords.x1 + TEXT_X);
    area.y1 = (lv_coord_t)(row->coords.y1 + y);
    area.x2 = row->coords.x2;
    area.y2 = (lv_coord_t)(area.y1 + font->line_height - 1);
    lv_draw_label(ctx, &dsc, &area, text, NULL);
}

static void draw_switch(lv_draw_ctx_t * ctx, const lv_obj_t * row, bool on)
{
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.radius = LV_RADIUS_CIRCLE;
    dsc.bg_color = on ? ui_colors.text_blue : ui_colors.track;
    dsc.border_color = ui_colors.accent;
    dsc.border_width = on ? 0 : SWITCH_BORDER;
    lv_area_t area;
    area.x1 = (lv_coord_t)(row->coords.x1 + SWITCH_X);
    area.y1 = (lv_coord_t)(row->coords.y1 + SWITCH_Y);
    area.x2 = (lv_coord_t)(area.x1 + SWITCH_WIDTH - 1);
    area.y2 = (lv_coord_t)(area.y1 + SWITCH_HEIGHT - 1);
    lv_draw_rect(ctx, &dsc, &area);

    dsc.bg_color = on ? ui_colors.background : ui_colors.accent;
    dsc.border_width = 0;
    area.x1 = (lv_coord_t)(area.x1 + (on ? SWITCH_WIDTH - KNOB_IN - KNOB_SIZE : KNOB_IN));
    area.y1 = (lv_coord_t)(area.y1 + KNOB_IN);
    area.x2 = (lv_coord_t)(area.x1 + KNOB_SIZE - 1);
    area.y2 = (lv_coord_t)(area.y1 + KNOB_SIZE - 1);
    lv_draw_rect(ctx, &dsc, &area);
}

/* Such as "Weekdays" or "Mo We Fr" */
static void describe_days(uint8_t days, char * text, size_t size)
{
    static const char * const DAYS[7] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};
    const char * name = days == 0x00 ? "Once" : days == 0x7F ? "Every day" : days == 0x1F ? "Weekdays"
                        : days == 0x60 ? "Weekends" : NULL;
    if(name) {
        lv_snprintf(text, size, "%s", name);
        return;
    }
    size_t length = 0;
    for(int day = 0; day < 7 && length < size; day++) {
        if(!(days & UI_ALARM_DAY(day))) continue;
        length += (size_t)lv_snprintf(text + length, size - length, "%s%s", length ? " " : "", DAYS[day]);
    }
}

static void draw_row(lv_event_t * e)
{
    const lv_obj_t * row = lv_event_get_target(e);
    const ui_alarm_item_t * alarm = alarm_of(e);
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);

    char text[24];
    if(s_24_hour) lv_snprintf(text, sizeof(text), "%d:%02d", alarm->at.hour, alarm->at.minute);
    else {
        lv_snprintf(text, sizeof(text), "%d:%02d %s", alarm->at.hour % 12 ? alarm->at.hour % 12 : 12, alarm->at.minute,
                    alarm->at.hour < 12 ? "AM" : "PM");
    }
    draw_text(ctx, row, text, &ui_font_mogra_23, alarm->on ? ui_colors.text : ui_colors.text_blue, TIME_Y);
    describe_days(alarm->at.days, text, sizeof(text));
    draw_text(ctx, row, text, &ui_font_mogra_15, ui_colors.text_blue, DAYS_Y);
    draw_switch(ctx, row, alarm->on);
}

/* A short tap and a long press, but not the end of a long press */
static void add_touch(lv_obj_t * obj, lv_event_cb_t tapped, void * number)
{
    lv_obj_add_event_cb(obj, tapped, LV_EVENT_SHORT_CLICKED, number);
    lv_obj_add_event_cb(obj, on_hold, LV_EVENT_LONG_PRESSED, number);
}

static lv_obj_t * add_row(int i)
{
    void * const number = (void *)(intptr_t)i;  // NOLINT(performance-no-int-to-ptr): only kept, never followed
    lv_obj_t * row = lv_obj_create(s_list);
    lv_obj_remove_style_all(row);
    lv_obj_add_style(row, &ui_style_row, 0);
    lv_obj_add_style(row, &ui_style_row_pressed, LV_STATE_PRESSED);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(row, ROW_X, (lv_coord_t)(FIRST_ROW + i * PITCH));
    lv_obj_set_size(row, ROW_WIDTH, ROW_HEIGHT);
    lv_obj_add_event_cb(row, draw_row, LV_EVENT_DRAW_MAIN, number);
    add_touch(row, on_row, number);
    UI_NAME(row, ROW_NAMES[i]);

    lv_obj_t * touch = lv_obj_create(row);
    lv_obj_remove_style_all(touch);
    lv_obj_add_flag(touch, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_clear_flag(touch, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(touch, ROW_WIDTH - TOUCH_WIDTH - lv_obj_get_style_pad_left(row, 0), 0);
    lv_obj_set_size(touch, TOUCH_WIDTH, ROW_HEIGHT);
    add_touch(touch, on_switch, number);
    return row;
}

/* ---- The list ---- */
static void on_scroll(lv_event_t * e)
{
    LV_UNUSED(e);
    const lv_coord_t scrolled = lv_obj_get_scroll_y(s_list);
    for(int i = 0; i < s_row_count; i++) {
        const int top = LIST_TOP + FIRST_ROW + i * PITCH - scrolled;
        const int outside = LV_MAX(LIST_TOP - top, top + ROW_HEIGHT - LIST_BOTTOM);
        const lv_coord_t x = (lv_coord_t)(ROW_X + LV_CLAMP(0, outside, MOST_SHIFT));
        if(x != lv_obj_get_style_x(s_rows[i], 0)) lv_obj_set_x(s_rows[i], x);
    }
}

/* How far the list scrolls: until the button ends at LIST_BOTTOM, which puts a row at LIST_TOP */
static lv_coord_t furthest(void)
{
    return (lv_coord_t)(s_row_count > ROWS_THAT_FIT ? FIRST_ROW + (s_row_count - ROWS_THAT_FIT) * PITCH : 0);
}

/* As little as it takes */
static void bring_into_view(int i)
{
    const lv_coord_t top = (lv_coord_t)(FIRST_ROW + i * PITCH);
    const lv_coord_t lowest = LIST_BOTTOM - LIST_TOP - ROW_HEIGHT;
    const lv_coord_t scrolled = lv_obj_get_scroll_y(s_list);
    if(top < scrolled) lv_obj_scroll_to_y(s_list, top, LV_ANIM_OFF);
    else if(top - scrolled > lowest) lv_obj_scroll_to_y(s_list, (lv_coord_t)(top - lowest), LV_ANIM_OFF);
}

/* Puts the alarms into the rows there are, so that the list stays where it was scrolled to */
static void show_rows(void)
{
    const bool opened = s_row_count == 0;
    while(s_row_count > s_count) lv_obj_del(s_rows[--s_row_count]);
    for(; s_row_count < s_count; s_row_count++) s_rows[s_row_count] = add_row(s_row_count);

    /* The list stops with a row at the top, or not scrolled */
    for(int i = 0; i < s_row_count; i++) {
        if(FIRST_ROW + i * PITCH <= furthest()) lv_obj_add_flag(s_rows[i], LV_OBJ_FLAG_SNAPPABLE);
        else lv_obj_clear_flag(s_rows[i], LV_OBJ_FLAG_SNAPPABLE);
    }
    /* A list that fits does not scroll, so that a pull down on it still opens quick settings */
    const bool scrolls = furthest() > 0;
    if(scrolls) lv_obj_add_flag(s_list, LV_OBJ_FLAG_SCROLLABLE);
    else lv_obj_clear_flag(s_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_y(s_add, (lv_coord_t)(FIRST_ROW + s_row_count * PITCH + (scrolls ? 8 : 0)));

    lv_obj_update_layout(s_list);
    const lv_coord_t scrolled = lv_obj_get_scroll_y(s_list);
    const lv_coord_t wanted = LV_MIN(opened ? s_come_back : scrolled, furthest());
    if(wanted != scrolled) lv_obj_scroll_to_y(s_list, wanted, LV_ANIM_OFF);  /* It would stop a scroll that is going on */
    for(int i = 0; s_find && i < s_count; i++) {
        const ui_alarm_t * at = &s_alarms[i].at;
        if(at->hour != s_changed.hour || at->minute != s_changed.minute || at->days != s_changed.days) continue;
        bring_into_view(i);
        break;
    }
    on_scroll(NULL);
    lv_obj_invalidate(s_list);
}

/* From a day on, without the minutes */
static void show_next(int minutes)
{
    const int days = minutes / (24 * 60), hours = minutes / 60 % 24;
    if(minutes < 0) lv_label_set_text_static(s_next, "No alarm is on");
    else if(days > 0 && hours == 0) lv_label_set_text_fmt(s_next, "Next in %d day%s", days, days > 1 ? "s" : "");
    else if(days > 0) lv_label_set_text_fmt(s_next, "Next in %d day%s %d h", days, days > 1 ? "s" : "", hours);
    else if(hours > 0 && minutes % 60 == 0) lv_label_set_text_fmt(s_next, "Next in %d h", hours);
    else if(hours > 0) lv_label_set_text_fmt(s_next, "Next in %d h %d min", hours, minutes % 60);
    else lv_label_set_text_fmt(s_next, "Next in %d min", minutes);
}

/* ---- The views ---- */
static lv_obj_t * add_text(lv_obj_t * parent, lv_style_t * style, lv_coord_t x, lv_coord_t y, lv_coord_t width,
                           lv_coord_t height)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    return label;
}

/* In the middle of the screen's width */
static lv_obj_t * add_button(lv_obj_t * parent, const char * text, lv_coord_t y, lv_coord_t width,
                             lv_event_cb_t clicked)
{
    lv_obj_t * button = lv_obj_create(parent);
    lv_obj_remove_style_all(button);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SNAPPABLE);
    lv_obj_set_style_bg_color(button, ui_colors.text_blue, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(button, (lv_coord_t)((LV_HOR_RES - width) / 2), y);
    lv_obj_set_size(button, width, 48);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t * label = add_text(button, &ui_style_text_key, 0, 12, width, 24);
    lv_obj_set_style_text_color(label, ui_colors.background, 0);
    lv_label_set_text_static(label, text);
    return button;
}

static void add_mascot(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * mascot = lv_img_create(s_screen);
    lv_img_set_src(mascot, image);
    lv_obj_set_pos(mascot, x, y);
    UI_NAME(mascot, "Mascot");
}

static void show_list(void)
{
    /* Figma 58760:779 */
    s_list = lv_obj_create(s_screen);
    lv_obj_remove_style_all(s_list);
    lv_obj_set_size(s_list, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_pad_top(s_list, LIST_TOP, 0);
    lv_obj_set_style_pad_bottom(s_list, LV_VER_RES - LIST_BOTTOM, 0);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    lv_obj_set_scroll_snap_y(s_list, LV_SCROLL_SNAP_START);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(s_list, on_scroll, LV_EVENT_SCROLL, NULL);
    UI_NAME(s_list, "List");

    /* Figma 58760:797, 58760:798. Positions count from LIST_TOP */
    lv_obj_t * title = ui_SettingsTitle_create(s_list, "Alarms");
    lv_obj_set_y(title, 14 - LIST_TOP);
    lv_obj_clear_flag(title, LV_OBJ_FLAG_SNAPPABLE);
    s_next = add_text(s_list, &ui_style_text_label, 60, 47 - LIST_TOP, 240, 18);
    lv_obj_set_style_text_font(s_next, &ui_font_mogra_15, 0);
    lv_obj_clear_flag(s_next, LV_OBJ_FLAG_SNAPPABLE);
    UI_NAME(s_next, "NextAlarm");

    /* Without anything to see. The list snaps to it, to stop with the title in place */
    lv_obj_t * top = lv_obj_create(s_list);
    lv_obj_remove_style_all(top);
    lv_obj_set_pos(top, 0, 0);
    lv_obj_set_size(top, 1, 1);
    lv_obj_clear_flag(top, LV_OBJ_FLAG_CLICKABLE);

    /* Figma 58760:795, 58760:796 */
    s_add = add_button(s_list, "Add alarm", 0, 150, on_add);
    UI_NAME(s_add, "AddButton");
    UI_NAME(lv_obj_get_child(s_add, 0), "AddLabel");
}

static void show_empty(void)
{
    /* Figma 58760:801, 58760:802, 58760:803, 58760:804 */
    ui_SettingsTitle_create(s_screen, "Alarms");
    add_mascot(&ui_img_mascot4, 135, 56);
    lv_obj_t * message = add_text(s_screen, &ui_style_text_body, 40, 188, 280, 27);
    lv_label_set_text_static(message, "No alarms yet.");
    UI_NAME(message, "Message");
    lv_obj_t * button = add_button(s_screen, "Add alarm", 252, 150, on_add);
    UI_NAME(button, "MainButton");
    UI_NAME(lv_obj_get_child(button, 0), "MainLabel");
    LV_UNUSED(button);
}

static void show_no_clock(void)
{
    /* Figma 58760:808, 58760:809, 58760:810, 58760:811, 58760:813 */
    ui_SettingsTitle_create(s_screen, "Alarms");
    lv_obj_t * time = add_text(s_screen, &ui_style_text_digits, 60, 62, 240, 48);
    lv_label_set_text_static(time, "--:--");
    UI_NAME(time, "ClockTime");
    lv_obj_t * message = add_text(s_screen, &ui_style_text_body, 40, 126, 280, 81);
    lv_label_set_text_static(message, "The clock is not\nset, so alarms\ncannot ring.");
    UI_NAME(message, "Message");
    lv_obj_t * button = add_button(s_screen, "Clock settings", 232, 180, on_clock_settings);
    UI_NAME(button, "MainButton");
    UI_NAME(lv_obj_get_child(button, 0), "MainLabel");
    LV_UNUSED(button);
    add_mascot(&ui_img_mascot_alarm, 160, 296);
}

static void show_view(view_t view)
{
    lv_obj_clean(s_screen);
    s_list = NULL;
    s_row_count = 0;
    s_view = view;
    if(view == VIEW_LIST) show_list();
    else if(view == VIEW_EMPTY) show_empty();
    else show_no_clock();
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    LV_UNUSED(ROW_NAMES);  /* UI_NAME does nothing in normal firmware */
    s_screen = screen;
    s_count = 0;           /* ui_event_opened() brings the alarms */
    s_left_to_edit = false;
    show_view(VIEW_EMPTY);
}

static void destroy(void)
{
    s_come_back = s_left_to_edit && s_view == VIEW_LIST ? lv_obj_get_scroll_y(s_list) : 0;
}

void ui_AlarmListScreen_set(const ui_alarm_item_t * alarms, int count, bool clock_known, int next_minutes)
{
    if(!ui_is_open(&ui_AlarmListScreen)) return;
    s_count = LV_CLAMP(0, count, UI_ALARM_MAX);
    for(int i = 0; i < s_count; i++) s_alarms[i] = alarms[i];

    const view_t view = !clock_known ? VIEW_NO_CLOCK : s_count > 0 ? VIEW_LIST : VIEW_EMPTY;
    if(view != s_view) {
        ui_ignore_touch();  /* Or a finger on what goes away would press what comes in its place, such as a switch */
        show_view(view);
    }
    if(view == VIEW_LIST) {
        show_rows();
        show_next(next_minutes);
    }
    s_find = false;
}

void ui_AlarmListScreen_set_24_hour(bool on)
{
    s_24_hour = on;
    if(ui_is_open(&ui_AlarmListScreen)) lv_obj_invalidate(s_screen);
}

const ui_screen_t ui_AlarmListScreen = {
    .name = "AlarmListScreen",
    .create = create,
    .destroy = destroy,
};
