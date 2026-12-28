#include "../ui.h"
#include "../ui_date.h"

#include <string.h>

#define LOOK_MS     500
#define NAME_WIDTH  292
#define SOON        60   /* Minutes. From then on the mascot says not to be late */

/* Everything that decides where things are. When it changes, the screen is made again */
typedef struct {
    ui_calendar_state_t state;
    ui_event_show_t show;
    bool two_lines;  /* The name does not fit in one */
    bool has_then;
    bool late;
} layout_t;

/* Valid only while the screen is open */
static lv_obj_t * s_screen;
static lv_timer_t * s_timer;
static bool s_shown;
static layout_t s_layout;
/* Only with UI_CALENDAR_READY. The last two only if there is something to say */
static lv_obj_t * s_time, * s_name, * s_when, * s_speech, * s_then, * s_age;

/* ---- Parts ---- */
static lv_obj_t * add_picture(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * picture = lv_img_create(s_screen);
    lv_img_set_src(picture, image);
    lv_obj_set_pos(picture, x, y);
    return picture;
}

static lv_obj_t * add_label(const lv_font_t * font, bool black, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * label = lv_label_create(s_screen);
    lv_obj_add_style(label, &ui_style_text_title, 0);
    if(black) lv_obj_add_style(label, &ui_style_text_black, 0);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_label_set_text_static(label, "");
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    return label;
}

/* Only what is new is drawn again, because this is called twice a second. A text that ends in dots is not what
 * lv_label_get_text returns, so the whole one is kept */
static void set_text(lv_obj_t * label, char * shown, size_t size, const char * text)
{
    if(strcmp(shown, text) == 0) return;
    lv_snprintf(shown, size, "%s", text);
    lv_label_set_text(label, text);
}

/* The middle of a line would be that of its words and the space after them */
static void break_line(char * text)
{
    const uint32_t length = _lv_txt_get_next_line(text, &ui_font_mogra_23, 0, NAME_WIDTH, NULL, LV_TEXT_FLAG_NONE);
    if(length > 0 && text[length] != '\0' && text[length - 1] == ' ') text[length - 1] = '\n';
}

/* ---- The words ---- */
static int dial_hour(int hour, bool hour_24)
{
    return hour_24 ? hour : hour % 12 ? hour % 12 : 12;
}

static void describe_time(const ui_calendar_t * calendar, char * text, size_t size)
{
    switch(calendar->show) {
        case UI_EVENT_NEXT:
            ui_format_time(text, size, calendar->start.hour, calendar->start.minute, calendar->hour_24);
            break;
        case UI_EVENT_NOW:
            /* Without AM and PM, or it would not fit. It is now, so they are clear */
            lv_snprintf(text, size, "%d:%02d - %d:%02d", dial_hour(calendar->start.hour, calendar->hour_24),
                        calendar->start.minute, dial_hour(calendar->end.hour, calendar->hour_24), calendar->end.minute);
            break;
        case UI_EVENT_WHOLE_DAY:
            lv_snprintf(text, size, "All day");
            break;
        default:
            lv_snprintf(text, size, "Nothing left today");
            break;
    }
}

/* Such as "25 minutes" or "2 hours 5 min" */
static void describe_minutes(uint32_t minutes, char * text, size_t size)
{
    const unsigned hours = minutes / 60, rest = minutes % 60;
    if(hours == 0) lv_snprintf(text, size, "%u minute%s", rest, rest == 1 ? "" : "s");
    else if(rest == 0) lv_snprintf(text, size, "%u hour%s", hours, hours == 1 ? "" : "s");
    else lv_snprintf(text, size, "%u hour%s %u min", hours, hours == 1 ? "" : "s", rest);
}

/* Such as "Tomorrow, 9:00 AM", "Friday, all day" or "Jan 8, 9:00 AM" */
static void describe_later(const ui_calendar_t * calendar, char * text, size_t size)
{
    static const char * const DAYS[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    char day[16], time[16] = "all day";
    if(calendar->then_days <= 1) lv_snprintf(day, sizeof(day), "Tomorrow");
    else if(calendar->then_days < 7) lv_snprintf(day, sizeof(day), "%s", DAYS[calendar->then_weekday % 7]);
    else lv_snprintf(day, sizeof(day), "%s %d", ui_month_name(calendar->then.month), calendar->then.day);
    if(!calendar->then_whole_day) {
        ui_format_time(time, sizeof(time), calendar->then.hour, calendar->then.minute, calendar->hour_24);
    }
    lv_snprintf(text, size, "%s, %s", day, time);
}

static void describe_when(const ui_calendar_t * calendar, char * text, size_t size)
{
    char length[32];
    describe_minutes(calendar->minutes, length, sizeof(length));
    switch(calendar->show) {
        case UI_EVENT_NEXT:
            lv_snprintf(text, size, "In %s", length);
            break;
        case UI_EVENT_NOW:
            lv_snprintf(text, size, "%s left", length);
            break;
        case UI_EVENT_WHOLE_DAY:
            if(calendar->more_whole_days == 0) lv_snprintf(text, size, "Nothing else today");
            else lv_snprintf(text, size, "And %d more all day", calendar->more_whole_days);
            break;
        default:
            if(calendar->has_then) describe_later(calendar, text, size);
            else text[0] = '\0';
            break;
    }
}

/* What the mascot says. Two short lines fit */
static const char * find_words(const ui_calendar_t * calendar)
{
    if(calendar->late) return calendar->connected ? "I got no\nanswer. :(" : "I cannot\nlook. :(";
    switch(calendar->show) {
        case UI_EVENT_NEXT:
            return calendar->minutes <= SOON ? "Do not\nbe late!" : "Plenty\nof time!";
        case UI_EVENT_NOW:
            return "Shh, it\nhas begun!";
        case UI_EVENT_WHOLE_DAY:
            return "All day\nlong? :O";
        default:
            return "Nap time!\n:D";
    }
}

/* ---- The event ---- */
static char s_text_time[32], s_text_name[112], s_text_when[48], s_text_then[128], s_text_age[48], s_text_speech[24];

static void add_event(void)
{
    static const char * const TITLES[] = {"Today", "Now", "Today", "Calendar"};  /* By ui_event_show_t */
    const bool nothing = s_layout.show == UI_EVENT_NOTHING_TODAY;
    s_text_time[0] = s_text_name[0] = s_text_when[0] = s_text_then[0] = s_text_age[0] = s_text_speech[0] = '\0';
    ui_SettingsTitle_create(s_screen, TITLES[s_layout.show]);

    /* Figma 58799:1201 to 58799:1203 */
    s_time = add_label(nothing ? &ui_font_mogra_28 : &ui_font_mogra_39, false, 30, nothing ? 62 : 56, 300, 50);
    UI_NAME(s_time, "Time");
    /* Two lines are 1 px to the right of the layer, because the letters start that much later in Figma */
    s_name = s_layout.two_lines && !nothing ? add_label(&ui_font_mogra_23, true, 35, 106, NAME_WIDTH, 54)
                                            : add_label(nothing ? &ui_font_mogra_23 : &ui_font_mogra_28, true, 34, 112,
                                                        NAME_WIDTH, 34);
    UI_NAME(s_name, "EventName");
    s_when = add_label(&ui_font_mogra_17, false, 34, s_layout.two_lines && !nothing ? 162 : 150, NAME_WIDTH, 20);
    UI_NAME(s_when, "When");
    s_then = NULL;
    if(s_layout.has_then && s_layout.show == UI_EVENT_NOW) {
        /* Figma 58799:1254 */
        s_then = add_label(&ui_font_mogra_15, true, 34, s_layout.two_lines ? 184 : 174, NAME_WIDTH, 18);
        UI_NAME(s_then, "Then");
    }

    /* Figma 58799:1189 to 58799:1191 */
    lv_obj_t * bubble = add_picture(&ui_img_speech_bubble_mood, 88, 206);
    UI_NAME(bubble, "SpeechBubble");
    s_speech = add_label(&ui_font_mogra_15, true, 100, 224, 116, 36);
    UI_NAME(s_speech, "SpeechText");
    lv_obj_t * mascot = add_picture(&ui_img_mascot_small, 218, 242);
    UI_NAME(mascot, "Mascot");

    s_age = NULL;
    if(s_layout.late) {
        /* Figma 58799:1305 */
        s_age = add_label(&ui_font_mogra_12, false, 70, 312, 220, 15);
        UI_NAME(s_age, "Age");
    }
    LV_UNUSED(bubble);
    LV_UNUSED(mascot);
}

static void show_event(const ui_calendar_t * calendar)
{
    char text[128];
    describe_time(calendar, text, sizeof(text));
    set_text(s_time, s_text_time, sizeof(s_text_time), text);

    if(calendar->show != UI_EVENT_NOTHING_TODAY) lv_snprintf(text, sizeof(text), "%s", calendar->name);
    else if(calendar->has_then) lv_snprintf(text, sizeof(text), "Next: %s", calendar->then_name);
    else lv_snprintf(text, sizeof(text), "Nor in the next %d days", calendar->days_ahead);
    if(s_layout.two_lines && calendar->show != UI_EVENT_NOTHING_TODAY) break_line(text);
    set_text(s_name, s_text_name, sizeof(s_text_name), text);

    describe_when(calendar, text, sizeof(text));
    set_text(s_when, s_text_when, sizeof(s_text_when), text);
    set_text(s_speech, s_text_speech, sizeof(s_text_speech), find_words(calendar));
    if(s_then) {
        char time[16];
        ui_format_time(time, sizeof(time), calendar->then.hour, calendar->then.minute, calendar->hour_24);
        lv_snprintf(text, sizeof(text), "Then %s, %s", time, calendar->then_name);
        set_text(s_then, s_text_then, sizeof(s_text_then), text);
    }
    if(s_age) {
        const unsigned minutes = calendar->age_minutes;
        const unsigned count = minutes < 60 ? minutes : minutes / 60;
        lv_snprintf(text, sizeof(text), "From %u %s%s ago%s", count, minutes < 60 ? "minute" : "hour", count == 1 ? "" : "s",
                    calendar->connected ? "" : ", no Wi-Fi");
        set_text(s_age, s_text_age, sizeof(s_text_age), text);
    }
}

/* ---- Without an event ---- */
static void on_join(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_WifiListScreen);
}

static void on_add(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_UploadScreen);
}

static void add_mascot(lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * mascot = add_picture(&ui_img_mascot4, x, y);
    UI_NAME(mascot, "Mascot");
    LV_UNUSED(mascot);
}

static void add_no_wifi(void)
{
    /* Figma 58799:1338. The symbol and the mark are those of RadioStationsScreen */
    add_mascot(72, 60);
    lv_obj_t * symbol = add_picture(&ui_img_wifi_large, 186, 62);
    lv_obj_t * mark = add_picture(&ui_img_cross, 252, 120);
    lv_obj_set_style_img_recolor(symbol, ui_colors.icon, 0);
    lv_obj_set_style_img_recolor(mark, ui_colors.error, 0);
    lv_obj_set_style_img_recolor_opa(symbol, LV_OPA_COVER, 0);
    lv_obj_set_style_img_recolor_opa(mark, LV_OPA_COVER, 0);
    UI_NAME(symbol, "WifiSymbol");
    UI_NAME(mark, "NoWifiMark");
    ui_add_message(s_screen, "The calendar\nneeds Wi-Fi.", 174);
    ui_add_main_button(s_screen, "Join Wi-Fi", 248, on_join);
}

static void add_view(void)
{
    if(s_layout.state == UI_CALENDAR_READY) {
        add_event();
        return;
    }
    ui_SettingsTitle_create(s_screen, "Calendar");
    switch(s_layout.state) {
        case UI_CALENDAR_NO_WIFI:
            add_no_wifi();
            break;
        case UI_CALENDAR_NOT_SET_UP:
            /* Figma 58799:1331 */
            add_mascot(135, 50);
            ui_add_message(s_screen, "Add your\ncalendar from the\nupload page.", 156);
            ui_add_main_button(s_screen, "Add link", 252, on_add);
            break;
        case UI_CALENDAR_BAD_LINK:
            /* Figma 58799:1351 */
            add_mascot(135, 50);
            ui_add_message(s_screen, "That link does not\nwork. Add it again.", 156);
            ui_add_main_button(s_screen, "Add link", 252, on_add);
            break;
        default:
            /* Figma 58799:1428 and 58799:1433 */
            add_mascot(135, 68);
            ui_add_message(s_screen, s_layout.state == UI_CALENDAR_NO_ANSWER
                                         ? "I got no answer.\nI will try again\nin a minute."
                                         : "Reading your\ncalendar...", 190);
            break;
    }
}

/* ---- What to show ---- */
static layout_t find_layout(const ui_calendar_t * calendar)
{
    layout_t layout = {.state = calendar->state};
    if(layout.state != UI_CALENDAR_READY) return layout;
    layout.show = calendar->show;
    layout.has_then = calendar->has_then;
    layout.late = calendar->late;
    layout.two_lines = lv_txt_get_width(calendar->name, (uint32_t)strlen(calendar->name), &ui_font_mogra_28, 0,
                                        LV_TEXT_FLAG_NONE) > NAME_WIDTH;
    return layout;
}

static bool is_same(const layout_t * a, const layout_t * b)
{
    return a->state == b->state && a->show == b->show && a->two_lines == b->two_lines && a->has_then == b->has_then &&
           a->late == b->late;
}

static void look(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    ui_calendar_t calendar;
    ui_event_calendar_now(&calendar);
    const layout_t layout = find_layout(&calendar);
    if(!s_shown || !is_same(&layout, &s_layout)) {
        if(s_shown) ui_ignore_touch();  /* Or it would press what only just appeared under it */
        lv_obj_clean(s_screen);
        s_shown = true;
        s_layout = layout;
        add_view();
    }
    if(layout.state == UI_CALENDAR_READY) show_event(&calendar);
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_screen = screen;
    s_shown = false;
    ui_event_calendar_watch(true);
    look(NULL);
    s_timer = lv_timer_create(look, LOOK_MS, NULL);
}

static void destroy(void)
{
    lv_timer_del(s_timer);
    ui_event_calendar_watch(false);
}

const ui_screen_t ui_CalendarScreen = {
    .name = "CalendarScreen",
    .create = create,
    .destroy = destroy,
};
