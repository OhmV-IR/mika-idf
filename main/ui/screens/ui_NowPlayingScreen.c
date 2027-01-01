/**
 * The home screen: the song that the music player is on, with its controls and a progress bar to drag. Without a card or
 * without songs, it says so instead. While the radio is what was played last, it shows the station: its widgets take the
 * place of all those of the music, and the other way round. Small battery and Wi-Fi icons are at the top left, and below
 * them one of headphones while the sound goes to those. At the top right are a mark for unread messages of the device, and
 * below it one while there is a timer. Firmware without the music always shows the station.
 */
#include <string.h>

#include "../ui.h"
#include "../components/ui_Cover.h"

#define BUTTON_Y       153
#define BUTTON_SIZE    27
#define BUTTON_REACH   15  /* Around each button, which is small */
#define BUTTON_ROUND   9   /* How much wider the round background of a button is on each side */

#define BAR_X          47
#define BAR_Y          223
#define BAR_WIDTH      264
#define BAR_HEIGHT     14
#define BAR_LINE       4   /* Thick */
#define BAR_GAP        4   /* Between the part that was played and the rest */
#define BAR_KNOB       12  /* Across. Only shown while it is dragged */

/* The round glass cuts off what is further right than this */
#define TITLE_WIDTH    112
#define ARTIST_WIDTH   68

/* Longer texts are cut off, which keeps the small LVGL heap from filling up */
#define MOST_TEXT      120

#define BATTERY_LOW    20  /* Percent */

/* The marks beside the cover or the radio's picture: that of the unread messages, where Figma has it on the music, and
 * below it that of the timer. Both take touches up to 10 px around them, which must not reach into the other one. The
 * radio has the name of the station right above them, and the song right below */
#define MARK_X         222
#define UNREAD_Y       58
#define UNREAD_RADIO_Y 48
#define TIMER_Y        96
#define TIMER_RADIO_Y  89

#define DOTS           3    /* While the radio connects */
#define DOT_SIZE       10
#define DOT_PITCH      22
#define DOT_STEP_MS    400  /* Until the next one is lit */

/* Valid only while the screen is open */
static lv_obj_t * s_screen;
#if CONFIG_MIKA_BATTERY
static lv_obj_t * s_battery;
#endif
#if CONFIG_MIKA_WIFI
static lv_obj_t * s_wifi;
#endif
#if CONFIG_MIKA_BLUETOOTH
static lv_obj_t * s_headphones;     /* NULL while there are none */
#endif
#if CONFIG_MIKA_TIMER
static lv_obj_t * s_timer_mark;
#endif
#if CONFIG_MIKA_MESSAGES
static lv_obj_t * s_unread_mark;
#endif

#if CONFIG_MIKA_MUSIC
/* Valid only while it shows the music */
static lv_obj_t * s_title_box;
static lv_obj_t * s_title;
static lv_obj_t * s_artist_box;
static lv_obj_t * s_artist;
static lv_obj_t * s_cover;
static lv_obj_t * s_shuffle;
static lv_obj_t * s_previous;
static lv_obj_t * s_play;
static lv_obj_t * s_next;
static lv_obj_t * s_repeat;
static lv_obj_t * s_repeat_one;
static lv_obj_t * s_bar;
static lv_obj_t * s_elapsed;
static lv_obj_t * s_total;
static lv_obj_t * s_decoration[4];  /* Waveform, mascot, speech bubble and what it says */
static lv_obj_t * s_problem[3];     /* Title, mascot and message, in place of all of the above */
#endif

#if CONFIG_MIKA_RADIO
/* Valid only while it shows the radio */
static lv_obj_t * s_station;
static lv_obj_t * s_song;           /* NULL while it is stopped */
static lv_obj_t * s_dots;
static lv_timer_t * s_dots_timer;   /* NULL if the radio is not connecting, also while the music is shown */
static int s_dot_lit;
static ui_radio_state_t s_radio_state;
#endif

/* What the screen shows */
static bool s_is_radio;
#if CONFIG_MIKA_MUSIC
static ui_music_t s_music;
static bool s_chosen;
static bool s_playing;
static bool s_shuffle_on;
static ui_repeat_t s_repeat_mode;
static uint32_t s_position;
static uint32_t s_seconds;
static uint32_t s_song_number;  /* Goes up when the title or the artist changes */
static uint32_t s_drag_song;    /* s_song_number when the drag started */
static bool s_dragging;
#endif
#if CONFIG_MIKA_BATTERY
static int s_percent;
#endif
#if CONFIG_MIKA_MESSAGES
static int s_unread;
#endif
#if CONFIG_MIKA_WIFI
static ui_wifi_t s_wifi_shown;
#endif
#if CONFIG_MIKA_BLUETOOTH
static bool s_on_headphones;        /* Kept while the screen is closed */
#endif

#if CONFIG_MIKA_MUSIC || CONFIG_MIKA_MESSAGES
static void set_hidden(lv_obj_t * obj, bool hidden)
{
    if(lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) return;  /* Or it is drawn again */
    if(hidden) lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
}
#endif

/* The same text again would start the scrolling again */
static bool set_text(lv_obj_t * label, const char * text)
{
    if(strcmp(lv_label_get_text(label), text) == 0) return false;
    lv_label_set_text(label, text);
    return true;
}

/* One line of at most MOST_TEXT bytes, which ends with a whole letter */
static void one_line(char * line, const char * text)
{
    size_t length = strlen(text);
    if(length > MOST_TEXT) {
        length = MOST_TEXT;
        while(length && ((unsigned char)text[length] & 0xC0) == 0x80) length--;  /* Inside a letter */
    }
    for(size_t i = 0; i < length; i++) line[i] = (unsigned char)text[i] < ' ' ? ' ' : text[i];
    line[length] = '\0';
}

static void draw_line(lv_draw_ctx_t * ctx, lv_color_t color, lv_coord_t x1, lv_coord_t x2, lv_coord_t y,
                      lv_coord_t height)
{
    if(x2 < x1) return;
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = color;
    dsc.radius = LV_RADIUS_CIRCLE;
    const lv_area_t area = {x1, y, x2, (lv_coord_t)(y + height - 1)};
    lv_draw_rect(ctx, &dsc, &area);
}

/* ---- The progress bar ---- */
#if CONFIG_MIKA_MUSIC

static void format_time(char * text, size_t size, uint32_t seconds)
{
    lv_snprintf(text, size, "%u:%02u", (unsigned)(seconds / 60), (unsigned)(seconds % 60));
}

static void show_times(uint32_t elapsed)
{
    char text[16];
    format_time(text, sizeof(text), elapsed);
    if(set_text(s_elapsed, text)) lv_obj_set_x(s_elapsed, strlen(text) > 4 ? 8 : 12);  /* Clear of the bar */

    if(s_seconds) format_time(text, sizeof(text), s_seconds);
    else lv_snprintf(text, sizeof(text), "--:--");
    if(!set_text(s_total, text)) return;
    /* As in Figma, unless it is so long that the round glass would cut it off */
    lv_obj_update_layout(s_total);
    lv_obj_set_x(s_total, LV_MIN(319, 349 - lv_obj_get_width(s_total)));
}

/* The flat linear progress indicator of Material 3, drawn here because lv_slider has no gap and no dot at the end */
static void draw_bar(lv_event_t * e)
{
    lv_obj_t * bar = lv_event_get_target(e);
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(bar, &a);

    const int32_t range = lv_slider_get_max_value(bar);
    const lv_coord_t played = (lv_coord_t)((int64_t)lv_slider_get_value(bar) * BAR_WIDTH / range);
    const lv_coord_t y = a.y1 + (BAR_HEIGHT - BAR_LINE) / 2;
    draw_line(ctx, ui_colors.track, played ? a.x1 + played + BAR_GAP : a.x1, a.x2, y, BAR_LINE);
    draw_line(ctx, ui_colors.accent, a.x1, a.x1 + played - 1, y, BAR_LINE);
    draw_line(ctx, ui_colors.accent, a.x2 - BAR_LINE + 1, a.x2, y, BAR_LINE);  /* The dot */
    if(s_dragging) {
        const lv_coord_t x = LV_CLAMP(a.x1, a.x1 + played - BAR_KNOB / 2, a.x2 - BAR_KNOB + 1);
        draw_line(ctx, ui_colors.text_blue, x, x + BAR_KNOB - 1, a.y1 + (BAR_HEIGHT - BAR_KNOB) / 2, BAR_KNOB);
    }
}

/* Shows where the song is, unless the finger is choosing that */
static void show_position(void)
{
    if(s_dragging) return;
    const int32_t range = s_seconds ? (int32_t)s_seconds : 1;
    const int32_t value = (int32_t)LV_MIN(s_position, (uint32_t)range);
    if(lv_slider_get_max_value(s_bar) != range || lv_slider_get_value(s_bar) != value) {
        lv_slider_set_range(s_bar, 0, range);
        lv_slider_set_value(s_bar, s_seconds ? value : 0, LV_ANIM_OFF);
        lv_obj_invalidate(s_bar);
    }
    /* A song of unknown length cannot be dragged through */
    if(s_seconds) lv_obj_add_flag(s_bar, LV_OBJ_FLAG_CLICKABLE);
    else lv_obj_clear_flag(s_bar, LV_OBJ_FLAG_CLICKABLE);
    show_times(s_position);
}

static void end_drag(void)
{
    s_dragging = false;
    lv_obj_invalidate(s_bar);
}

static void on_bar(lv_event_t * e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_PRESSED) {
        s_dragging = true;
        s_drag_song = s_song_number;
        return;
    }
    if(!s_dragging || (code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST)) return;

    if(s_drag_song != s_song_number || code == LV_EVENT_PRESS_LOST) {
        /* The song ended under the finger, which was not choosing a place in the next one, or the touch was taken away,
         * such as by a message that opens */
        end_drag();
        show_position();
        if(code == LV_EVENT_PRESSING) lv_indev_wait_release(lv_indev_get_act());
    }
    else if(code == LV_EVENT_PRESSING) {
        show_times((uint32_t)lv_slider_get_value(s_bar));
        lv_obj_invalidate(s_bar);
    }
    else {
        end_drag();
        s_position = (uint32_t)lv_slider_get_value(s_bar);
        show_times(s_position);
        ui_event_seek(s_position);
    }
}
#endif

/* ---- The buttons ---- */

static void on_play(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_play_pause();
}

static void on_previous(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_previous();
}

static void on_next(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_next();
}

#if CONFIG_MIKA_MUSIC
/* Shuffle and repeat change how they look when the player says that they changed */
static void on_shuffle(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_set_shuffle(!s_shuffle_on);
}

/* Off, all, one and off again */
static void on_repeat(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_set_repeat(s_repeat_mode == UI_REPEAT_OFF ? UI_REPEAT_ALL :
                        s_repeat_mode == UI_REPEAT_ALL ? UI_REPEAT_ONE : UI_REPEAT_OFF);
}
#endif

/* An icon that can be tapped. It gets a round background while it is pressed, and while it is checked */
static lv_obj_t * add_button(lv_obj_t * screen, const lv_img_dsc_t * image, lv_coord_t x, lv_event_cb_t clicked)
{
    lv_obj_t * button = lv_obj_create(screen);
    lv_obj_remove_style_all(button);
    lv_obj_clear_flag(button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(button, x, BUTTON_Y);
    lv_obj_set_size(button, BUTTON_SIZE, BUTTON_SIZE);
    lv_obj_set_ext_click_area(button, BUTTON_REACH);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_transform_width(button, BUTTON_ROUND, 0);
    lv_obj_set_style_transform_height(button, BUTTON_ROUND, 0);
    lv_obj_set_style_bg_color(button, ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(button, ui_colors.accent_mid, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t * icon = lv_img_create(button);
    lv_img_set_src(icon, image);
    lv_obj_set_style_img_recolor(icon, ui_colors.accent, 0);
    lv_obj_set_style_img_recolor_opa(icon, LV_OPA_COVER, 0);
    return button;
}

#if CONFIG_MIKA_MUSIC
/* Dark on its round background while on, and pale while off */
static void show_on(lv_obj_t * button, bool on)
{
    if(on) lv_obj_add_state(button, LV_STATE_CHECKED);
    else lv_obj_clear_state(button, LV_STATE_CHECKED);
    lv_obj_set_style_img_recolor(lv_obj_get_child(button, 0), on ? ui_colors.text_blue : ui_colors.accent, 0);
}
#endif

/* ---- Battery and Wi-Fi ---- */

#if CONFIG_MIKA_BATTERY
static void draw_battery(lv_event_t * e)
{
    if(s_percent < 0) return;
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);

    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_opa = LV_OPA_TRANSP;
    dsc.border_color = ui_colors.icon;
    dsc.border_width = 2;
    dsc.radius = 3;
    const lv_area_t body = {a.x1, a.y1, a.x2 - 3, a.y2};
    lv_draw_rect(ctx, &dsc, &body);

    dsc.bg_opa = LV_OPA_COVER;
    dsc.bg_color = ui_colors.icon;
    dsc.border_width = 0;
    dsc.radius = 0;
    const lv_area_t tip = {a.x2 - 2, a.y1 + 3, a.x2, a.y2 - 3};
    lv_draw_rect(ctx, &dsc, &tip);

    const lv_coord_t inside = lv_area_get_width(&body) - 6;
    const lv_coord_t level = (lv_coord_t)((LV_MIN(s_percent, 100) * inside + 50) / 100);
    if(!level) return;
    dsc.bg_color = s_percent <= BATTERY_LOW ? ui_colors.error : ui_colors.icon;
    const lv_area_t fill = {a.x1 + 3, a.y1 + 3, a.x1 + 2 + level, a.y2 - 3};
    lv_draw_rect(ctx, &dsc, &fill);
}
#endif

#if CONFIG_MIKA_WIFI
/* Dark when connected, else pale. A red cross when it failed, as in quick settings */
static void draw_wifi(lv_event_t * e)
{
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);
    const bool connected = s_wifi_shown == UI_QUICK_WIFI_CONNECTED || s_wifi_shown == UI_QUICK_WIFI_NO_INTERNET;

    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.color = connected ? ui_colors.icon : ui_colors.accent;
    arc.width = 2;
    arc.rounded = 1;
    const lv_point_t center = {(a.x1 + a.x2) / 2, a.y2 - 1};
    lv_draw_arc(ctx, &arc, &center, 12, 228, 312);
    lv_draw_arc(ctx, &arc, &center, 7, 228, 312);
    draw_line(ctx, arc.color, center.x - 1, center.x + 1, center.y - 2, 3);  /* The dot */

    if(s_wifi_shown != UI_QUICK_WIFI_NO_INTERNET && s_wifi_shown != UI_QUICK_WIFI_FAILED) return;
    lv_draw_line_dsc_t dsc;
    lv_draw_line_dsc_init(&dsc);
    dsc.color = ui_colors.error;
    dsc.width = 2;
    dsc.round_start = 1;
    dsc.round_end = 1;
    const lv_coord_t left = a.x2 - 5, right = a.x2, top = a.y2 - 5, bottom = a.y2;
    const lv_point_t lines[2][2] = {{{left, top}, {right, bottom}}, {{left, bottom}, {right, top}}};
    for(int i = 0; i < 2; i++) lv_draw_line(ctx, &dsc, &lines[i][0], &lines[i][1]);
}
#endif

/* A plain object that only draws */
static lv_obj_t * add_drawing(lv_obj_t * screen, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height,
                              lv_event_cb_t draw)
{
    lv_obj_t * obj = lv_obj_create(screen);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, width, height);
    lv_obj_add_event_cb(obj, draw, LV_EVENT_DRAW_MAIN, NULL);
    return obj;
}

/* ---- The rest ---- */

/* The bars of Figma 58698:321, which stand still. From the left of the first, and how tall */
static void draw_waveform(lv_event_t * e)
{
    static const uint8_t BARS[][2] = {
        {0, 11},   {7, 17},   {15, 11},  {22, 17},  {30, 15},  {38, 11},  {45, 17},  {53, 15},  {60, 11},
        {68, 17},  {77, 11},  {84, 15},  {93, 17},  {102, 11}, {111, 17}, {120, 11}, {129, 15}, {137, 17},
        {144, 11}, {151, 17}, {159, 11}, {167, 15}, {176, 17}, {183, 11}, {189, 17}, {196, 11}, {203, 15},
        {210, 11}, {216, 17}, {223, 11}, {230, 15}, {238, 17}, {245, 11}, {252, 15},
    };
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.bg_color = ui_colors.accent;
    for(size_t i = 0; i < sizeof(BARS) / sizeof(BARS[0]); i++) {
        const lv_coord_t x = a.x1 + BARS[i][0], height = BARS[i][1];
        const lv_coord_t y = a.y1 + 17 - height;  /* They stand on one line */
        const lv_area_t bar = {x, y, x + 2, y + height - 1};
        lv_draw_rect(ctx, &dsc, &bar);
    }
}

static lv_obj_t * add_image(lv_obj_t * screen, const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * picture = lv_img_create(screen);
    lv_img_set_src(picture, image);
    lv_obj_set_pos(picture, x, y);
    return picture;
}

/* A label that scrolls when its text is wider, in a box of the size of the Figma layer */
static lv_obj_t * add_scrolling_text(lv_obj_t * screen, lv_style_t * style, lv_coord_t x, lv_coord_t y,
                                     lv_coord_t box_width, lv_coord_t box_height, lv_coord_t width)
{
    lv_obj_t * label = ui_add_text(screen, style, "", x, y, box_width, box_height);
    lv_obj_set_style_text_letter_space(label, 1, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_width(label, width);
    return label;
}

#if CONFIG_MIKA_MUSIC
static lv_obj_t * add_centred_text(lv_obj_t * screen, lv_style_t * style, lv_coord_t x, lv_coord_t y,
                                   lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * label = ui_add_text(screen, style, "", x, y, width, height);
    lv_obj_set_width(label, width);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    return lv_obj_get_parent(label);
}

/* With a song, the title is where Figma has it. Without one, "Nothing playing" is in the middle */
static void place_title(bool chosen)
{
    lv_obj_set_pos(s_title_box, chosen ? 144 : 100, chosen ? 10 : 20);
    lv_obj_set_size(s_title_box, chosen ? 140 : 160, 29);
    lv_obj_set_width(s_title, chosen ? TITLE_WIDTH : 160);
    lv_obj_set_style_text_align(s_title, chosen ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
}
#endif

/* ---- Unread messages ---- */
#if CONFIG_MIKA_MESSAGES

static void on_unread(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_MessagesScreen);
}

static void show_unread(void)
{
    if(s_unread > 0) {
        char text[12];
        lv_snprintf(text, sizeof(text), "%d", s_unread);
        set_text(lv_obj_get_child(s_unread_mark, 0), text);
        if(lv_obj_has_flag(s_unread_mark, LV_OBJ_FLAG_HIDDEN)) UI_NAME(s_unread_mark, "UnreadMark");
    }
    set_hidden(s_unread_mark, s_unread <= 0);
}

/* Figma 58773:867. Hidden while nothing is unread */
static void add_unread(void)
{
    s_unread_mark = lv_obj_create(s_screen);
    lv_obj_remove_style_all(s_unread_mark);
    lv_obj_clear_flag(s_unread_mark, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(s_unread_mark, MARK_X, s_is_radio ? UNREAD_RADIO_Y : UNREAD_Y);
    lv_obj_set_size(s_unread_mark, 50, 28);
    lv_obj_set_ext_click_area(s_unread_mark, 10);
    lv_obj_set_style_radius(s_unread_mark, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_unread_mark, ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_color(s_unread_mark, ui_colors.accent_mid, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(s_unread_mark, LV_OPA_COVER, 0);
    lv_obj_add_flag(s_unread_mark, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(s_unread_mark, on_unread, LV_EVENT_CLICKED, NULL);

    lv_obj_t * number = lv_label_create(s_unread_mark);
    lv_obj_add_style(number, &ui_style_text_small, 0);
    lv_obj_add_style(number, &ui_style_text_black, 0);
    lv_obj_set_style_text_align(number, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(number, 27, 7);
    lv_obj_set_width(number, 14);
    lv_label_set_text(number, "");

    lv_obj_t * icon = add_image(s_unread_mark, &ui_img_unread, 9, 6);
    lv_obj_set_style_img_recolor(icon, ui_colors.icon, 0);
    lv_obj_set_style_img_recolor_opa(icon, LV_OPA_COVER, 0);
    show_unread();
}

void ui_NowPlayingScreen_set_unread(int count)
{
    if(!ui_is_open(&ui_NowPlayingScreen)) return;
    s_unread = count;
    show_unread();
}
#endif

/* ---- Headphones ---- */
#if CONFIG_MIKA_BLUETOOTH

/* Beside the cover or the radio's picture. Above the title of a problem, there is only room to the left of the others */
static void place_headphones(void)
{
    if(!s_headphones) return;
#if CONFIG_MIKA_MUSIC
    if(!s_is_radio && s_music != UI_MUSIC_READY) {
        lv_obj_set_pos(s_headphones, 58, 54);
        return;
    }
#endif
    lv_obj_set_pos(s_headphones, 108, 92);
}

static void show_headphones(void)
{
    if(!s_on_headphones) {
        if(s_headphones) lv_obj_del(s_headphones);
        s_headphones = NULL;
        return;
    }
    /* Figma 58806:1616 */
    s_headphones = add_image(s_screen, &ui_img_headphones_small, 0, 0);
    place_headphones();
    lv_obj_set_style_img_recolor(s_headphones, ui_colors.icon, 0);
    lv_obj_set_style_img_recolor_opa(s_headphones, LV_OPA_COVER, 0);
    UI_NAME(s_headphones, "HeadphonesMark");
}
#endif

#if CONFIG_MIKA_MUSIC
/* Shows what belongs to s_music and s_chosen, and hides the rest */
static void show_parts(void)
{
    const bool ready = s_music == UI_MUSIC_READY;
    lv_obj_t * const always[] = {s_title_box, s_cover, s_shuffle, s_play, s_repeat};
    lv_obj_t * const with_a_song[] = {s_artist_box, s_previous, s_next, s_bar, s_elapsed, s_total};
    for(size_t i = 0; i < sizeof(always) / sizeof(always[0]); i++) set_hidden(always[i], !ready);
    for(size_t i = 0; i < sizeof(with_a_song) / sizeof(with_a_song[0]); i++) {
        set_hidden(with_a_song[i], !ready || !s_chosen);
    }
    for(size_t i = 0; i < sizeof(s_decoration) / sizeof(s_decoration[0]); i++) set_hidden(s_decoration[i], !ready);
    for(size_t i = 0; i < sizeof(s_problem) / sizeof(s_problem[0]); i++) set_hidden(s_problem[i], ready);
    /* Beside the cover, or side by side above the title of the problem */
#if CONFIG_MIKA_MESSAGES
    lv_obj_set_y(s_unread_mark, ready ? UNREAD_Y : 44);
#endif
#if CONFIG_MIKA_TIMER
    if(ready) lv_obj_set_pos(s_timer_mark, MARK_X, TIMER_Y);
    else lv_obj_set_pos(s_timer_mark, 122, 28);
#endif
#if CONFIG_MIKA_BLUETOOTH
    place_headphones();
#endif
}

static void show_problem(ui_music_t music)
{
    const char * title = "No songs";
    const char * message = "";
    if(music == UI_MUSIC_NO_CARD) {
        title = "No SD card";
        message = "Put one in\nto play music.";
    }
    else if(music == UI_MUSIC_UNREADABLE) {
        title = "Cannot read card";
        message = "Use a FAT32 card.";
    }
    else if(music == UI_MUSIC_SEARCHING) {
        title = "Music";
        message = "Looking for songs\non the SD card...";
    }
    else if(music == UI_MUSIC_NO_SONGS) {
#if CONFIG_MIKA_UPLOAD
        message = "Add them from\nthe upload page.";
#else
        message = "Put some on\nthe SD card.";
#endif
    }
    set_text(lv_obj_get_child(s_problem[0], 0), title);
    set_text(lv_obj_get_child(s_problem[2], 0), message);
}
#endif

/* The mascot with its speech bubble. Returns the mascot, the bubble and what it says in parts */
static void add_mascot(lv_obj_t * parts[3])
{
    /* Figma 58699:238, 58699:239 and 116:383 */
    parts[0] = add_image(s_screen, &ui_img_mascot_stars, 251, 223);
    UI_NAME(parts[0], "Mascot");
    parts[1] = add_image(s_screen, &ui_img_hello_bubble, 160, 260);
    UI_NAME(parts[1], "SpeechBubble");
    lv_obj_t * speech = ui_add_text(s_screen, &ui_style_text_label, "Ello. \xC3\x89-low.\n(hello)!", 160, 283, 106, 41);
    lv_obj_add_style(speech, &ui_style_text_black, 0);
    lv_obj_set_width(speech, 106);
    lv_obj_set_style_text_align(speech, LV_TEXT_ALIGN_CENTER, 0);
    parts[2] = lv_obj_get_parent(speech);
    UI_NAME(parts[2], "SpeechText");
}

static lv_obj_t * add_waveform(void)
{
    /* Figma 58698:321 */
    lv_obj_t * waveform = add_drawing(s_screen, 48, 200, 256, 17, draw_waveform);
    UI_NAME(waveform, "Waveform");
    return waveform;
}

/* What both the music and the radio have */
static void add_status(void)
{
#if CONFIG_MIKA_BLUETOOTH
    s_headphones = NULL;
    show_headphones();
#endif

    /* Neither is in Figma */
#if CONFIG_MIKA_WIFI
    s_wifi = add_drawing(s_screen, 86, 59, 19, 14, draw_wifi);
#endif
#if CONFIG_MIKA_BATTERY
    s_battery = add_drawing(s_screen, 110, 61, 20, 10, draw_battery);
#endif

#if CONFIG_MIKA_TIMER
    /* Figma has the mark, 58753:680, but not on this screen's frames */
    s_timer_mark = ui_TimerMark_create(s_screen);
    lv_obj_set_pos(s_timer_mark, MARK_X, s_is_radio ? TIMER_RADIO_Y : TIMER_Y);
#endif

#if CONFIG_MIKA_MESSAGES
    add_unread();
#endif
}

static void stop_dots(void)
{
#if CONFIG_MIKA_RADIO
    if(s_dots_timer) lv_timer_del(s_dots_timer);
    s_dots_timer = NULL;
#endif
}

static void clear(void)
{
    stop_dots();
    lv_obj_clean(s_screen);
}

/* ---- The music ---- */
#if CONFIG_MIKA_MUSIC

static void show_music(void)
{
    clear();
    s_is_radio = false;
    lv_obj_t * screen = s_screen;

    /* Figma 36:839 and 36:840 */
    s_title = add_scrolling_text(screen, &ui_style_text_label, 144, 10, 140, 29, TITLE_WIDTH);
    lv_obj_add_style(s_title, &ui_style_text_black, 0);
    s_title_box = lv_obj_get_parent(s_title);
    UI_NAME(s_title_box, "Title");
    s_artist = add_scrolling_text(screen, &ui_style_text_small, 213, 25, 113, 21, ARTIST_WIDTH);
    s_artist_box = lv_obj_get_parent(s_artist);
    UI_NAME(s_artist_box, "Artist");

    /* Figma 110:204 */
    s_cover = ui_Cover_create(screen, UI_NOW_PLAYING_COVER);
    lv_obj_set_pos(s_cover, 143, 55);
    UI_NAME(s_cover, "AlbumArt");

    /* Figma 58698:317, 36:954, 36:967, 36:951 and 58698:319 */
    s_shuffle = add_button(screen, &ui_img_shuffle, 48, on_shuffle);
    UI_NAME(s_shuffle, "ShuffleButton");
    s_previous = add_button(screen, &ui_img_skip_previous, 105, on_previous);
    UI_NAME(s_previous, "PreviousButton");
    s_play = add_button(screen, &ui_img_play, 162, on_play);
    UI_NAME(s_play, "PauseButton");
    s_next = add_button(screen, &ui_img_skip_next, 219, on_next);
    UI_NAME(s_next, "NextButton");
    s_repeat = add_button(screen, &ui_img_repeat, 276, on_repeat);
    UI_NAME(s_repeat, "RepeatButton");
    s_repeat_one = lv_label_create(s_repeat);  /* "Repeat one", inside the arrows. Not in Figma */
    lv_obj_add_style(s_repeat_one, &ui_style_text_small, 0);
    lv_label_set_text(s_repeat_one, "1");
    lv_obj_center(s_repeat_one);
    lv_obj_add_flag(s_repeat_one, LV_OBJ_FLAG_HIDDEN);

    s_decoration[0] = add_waveform();

    /* Figma 46:509, 46:521 and 46:522 */
    s_bar = lv_slider_create(screen);
    lv_obj_remove_style_all(s_bar);
    lv_obj_set_pos(s_bar, BAR_X, BAR_Y);
    lv_obj_set_size(s_bar, BAR_WIDTH, BAR_HEIGHT);
    lv_obj_set_ext_click_area(s_bar, BUTTON_REACH);
    lv_obj_clear_flag(s_bar, LV_OBJ_FLAG_GESTURE_BUBBLE);  /* Dragging it is no swipe */
    lv_slider_set_range(s_bar, 0, 1);
    lv_obj_add_event_cb(s_bar, draw_bar, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(s_bar, on_bar, LV_EVENT_ALL, NULL);
    UI_NAME(s_bar, "ProgressBar");
    s_elapsed = lv_label_create(screen);
    s_total = lv_label_create(screen);
    lv_obj_t * const times[] = {s_elapsed, s_total};
    for(int i = 0; i < 2; i++) {
        lv_obj_add_style(times[i], &ui_style_text_small, 0);
        lv_obj_add_style(times[i], &ui_style_text_black, 0);
        lv_obj_set_style_text_letter_space(times[i], 1, 0);
        lv_label_set_text(times[i], "0:00");
    }
    lv_obj_set_pos(s_elapsed, 12, BAR_Y);
    lv_obj_set_width(s_elapsed, 45);
    lv_obj_set_pos(s_total, 319, BAR_Y);
    UI_NAME(s_elapsed, "ElapsedTime");
    UI_NAME(s_total, "TotalTime");

    add_mascot(&s_decoration[1]);  /* Over the end of the progress bar */

    /* Without music. Not in Figma: as UploadScreen:no-card (58752:670), but below the status icons */
    s_problem[0] = add_centred_text(screen, &ui_style_text_title, 40, 76, 280, 34);
    s_problem[1] = add_image(screen, &ui_img_mascot4, 135, 116);
    s_problem[2] = add_centred_text(screen, &ui_style_text_body, 40, 226, 280, 54);
    add_status();

    s_music = UI_MUSIC_READY;
    s_chosen = false;
    s_playing = false;
    s_shuffle_on = false;
    s_repeat_mode = UI_REPEAT_OFF;
    s_position = 0;
    s_seconds = 0;
    s_dragging = false;
    place_title(false);
    set_text(s_title, "Nothing playing");
    show_parts();
}

void ui_NowPlayingScreen_set(const ui_now_playing_t * now)
{
    if(!ui_is_open(&ui_NowPlayingScreen)) return;
    if(s_is_radio) {
        ui_ignore_touch();  /* A finger on the radio's controls does nothing to the music */
        show_music();
    }

    const bool chosen = now->music == UI_MUSIC_READY && now->chosen;
    if(now->music != s_music || chosen != s_chosen) {
        if(chosen != s_chosen) place_title(chosen);
        s_music = now->music;
        s_chosen = chosen;
        if(s_music != UI_MUSIC_READY) show_problem(s_music);
        show_parts();
    }

    char title[MOST_TEXT + 1], artist[MOST_TEXT + 1];
    one_line(title, chosen ? now->title : "Nothing playing");
    one_line(artist, chosen ? now->artist : "");
    const bool new_title = set_text(s_title, title);
    const bool new_artist = set_text(s_artist, artist);
    if(new_title || new_artist) s_song_number++;

    ui_Cover_set(s_cover, chosen ? now->cover : NULL, UI_NOW_PLAYING_COVER);

    const bool playing = chosen && now->playing;
    if(playing != s_playing) {
        s_playing = playing;
        lv_img_set_src(lv_obj_get_child(s_play, 0), playing ? &ui_img_pause : &ui_img_play);
    }
    if(now->shuffle != s_shuffle_on) {
        s_shuffle_on = now->shuffle;
        show_on(s_shuffle, s_shuffle_on);
    }
    if(now->repeat != s_repeat_mode) {
        s_repeat_mode = now->repeat;
        show_on(s_repeat, s_repeat_mode != UI_REPEAT_OFF);
        set_hidden(s_repeat_one, s_repeat_mode != UI_REPEAT_ONE);
    }

    s_position = chosen ? now->position : 0;
    s_seconds = chosen ? now->seconds : 0;
    if(chosen) show_position();
}
#endif

/* ---- The radio ---- */
#if CONFIG_MIKA_RADIO

static void draw_dots(lv_event_t * e)
{
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);
    for(int i = 0; i < DOTS; i++) {
        const lv_coord_t x = (lv_coord_t)(a.x1 + i * DOT_PITCH);
        draw_line(lv_event_get_draw_ctx(e), i == s_dot_lit ? ui_colors.text_blue : ui_colors.accent, x,
                  (lv_coord_t)(x + DOT_SIZE - 1), a.y1, DOT_SIZE);
    }
}

static void on_dots_timer(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    s_dot_lit = (s_dot_lit + 1) % DOTS;
    lv_obj_invalidate(s_dots);
}

/* A label of one line in the middle, which scrolls if its text is wider */
static lv_obj_t * add_radio_text(lv_coord_t x, lv_coord_t y, lv_coord_t width)
{
    lv_obj_t * label = add_scrolling_text(s_screen, &ui_style_text_label, x, y, width, 20, width);
    lv_obj_set_style_text_font(label, &ui_font_mogra_17_spaced, 0);  /* Has Figma's letter spacing in it */
    lv_obj_set_style_text_letter_space(label, 0, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    return label;
}

static void add_live_badge(void)
{
    /* Figma 58756:844 */
    lv_obj_t * badge = lv_obj_create(s_screen);
    lv_obj_remove_style_all(badge);
    lv_obj_clear_flag(badge, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(badge, 138, 222);
    lv_obj_set_size(badge, 84, 30);
    lv_obj_set_style_radius(badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(badge, ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_opa(badge, LV_OPA_COVER, 0);
    UI_NAME(badge, "LiveBadge");

    lv_obj_t * dot = lv_obj_create(badge);
    lv_obj_remove_style_all(dot);
    lv_obj_clear_flag(dot, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(dot, 16, 10);
    lv_obj_set_size(dot, DOT_SIZE, DOT_SIZE);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, ui_colors.error, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    UI_NAME(dot, "LiveDot");

    lv_obj_t * label = lv_label_create(badge);
    lv_obj_add_style(label, &ui_style_text_label, 0);
    lv_obj_add_style(label, &ui_style_text_black, 0);
    lv_label_set_text_static(label, "Live");
    lv_obj_set_pos(label, 34, 5);
    UI_NAME(label, "LiveLabel");
}

/* Each state has its own widgets, those of Figma 58756:774, 58756:847 and 58762:778 */
static void show_radio(ui_radio_state_t state)
{
    clear();
    s_is_radio = true;
    s_radio_state = state;

    s_station = add_radio_text(100, 24, 160);
    lv_obj_add_style(s_station, &ui_style_text_black, 0);
    UI_NAME(lv_obj_get_parent(s_station), "StationName");
    s_song = NULL;
    if(state != UI_RADIO_STOPPED) {
        s_song = add_radio_text(36, 121, 288);
        UI_NAME(lv_obj_get_parent(s_song), "SongTitle");
    }

    lv_obj_t * art = lv_obj_create(s_screen);
    lv_obj_remove_style_all(art);
    lv_obj_clear_flag(art, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(art, 148, 53);
    lv_obj_set_size(art, 64, 64);
    lv_obj_set_style_radius(art, 16, 0);
    lv_obj_set_style_bg_color(art, ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_opa(art, LV_OPA_COVER, 0);
    UI_NAME(art, "StationArt");
    lv_obj_t * icon = add_image(art, &ui_img_radio_large, 12, 12);
    lv_obj_set_style_img_recolor(icon, ui_colors.text_blue, 0);
    lv_obj_set_style_img_recolor_opa(icon, LV_OPA_COVER, 0);
    UI_NAME(icon, "RadioIcon");

    lv_obj_t * previous = add_button(s_screen, &ui_img_skip_previous, 105, on_previous);
    UI_NAME(previous, "PreviousButton");
    lv_obj_t * next = add_button(s_screen, &ui_img_skip_next, 219, on_next);
    UI_NAME(next, "NextButton");
    lv_obj_t * play = add_button(s_screen, state == UI_RADIO_STOPPED ? &ui_img_play : &ui_img_stop, 162, on_play);
    if(state == UI_RADIO_STOPPED) {
        UI_NAME(play, "PlayButton");
    }
    else {
        UI_NAME(play, "StopButton");
        UI_NAME(lv_obj_get_child(play, 0), "StopIcon");
    }
    LV_UNUSED(previous);
    LV_UNUSED(next);
    LV_UNUSED(play);

    if(state == UI_RADIO_LIVE) {
        add_waveform();
        add_live_badge();
    }
    else if(state == UI_RADIO_CONNECTING) {
        s_dot_lit = 0;
        s_dots = add_drawing(s_screen, 153, 204, (DOTS - 1) * DOT_PITCH + DOT_SIZE, DOT_SIZE, draw_dots);
        s_dots_timer = lv_timer_create(on_dots_timer, DOT_STEP_MS, NULL);
        UI_NAME(s_dots, "ConnectingDots");
    }

    lv_obj_t * mascot[3];
    add_mascot(mascot);
    add_status();
}

void ui_NowPlayingScreen_set_radio(const ui_radio_t * radio)
{
    if(!ui_is_open(&ui_NowPlayingScreen)) return;
    if(!s_is_radio) ui_ignore_touch();  /* A finger on the music's controls does nothing to the radio */
    if(!s_is_radio || radio->state != s_radio_state) show_radio(radio->state);

    char line[MOST_TEXT + 1];
    one_line(line, radio->station);
    set_text(s_station, line);
    if(!s_song) return;
    one_line(line, radio->state == UI_RADIO_LIVE ? radio->song : "Connecting\xE2\x80\xA6");
    set_text(s_song, line);
}
#endif

/* ---- Battery and Wi-Fi, over both ---- */

#if CONFIG_MIKA_BATTERY
void ui_NowPlayingScreen_set_battery(int percent)
{
    if(!ui_is_open(&ui_NowPlayingScreen) || percent == s_percent) return;
    s_percent = percent;
    lv_obj_invalidate(s_battery);
}
#endif

#if CONFIG_MIKA_WIFI
void ui_NowPlayingScreen_set_wifi(ui_wifi_t wifi)
{
    if(!ui_is_open(&ui_NowPlayingScreen) || wifi == s_wifi_shown) return;
    s_wifi_shown = wifi;
    lv_obj_invalidate(s_wifi);
}
#endif

#if CONFIG_MIKA_BLUETOOTH
void ui_NowPlayingScreen_set_headphones(bool on)
{
    if(on == s_on_headphones) return;
    s_on_headphones = on;
    if(ui_is_open(&ui_NowPlayingScreen)) show_headphones();
}
#endif

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");  /* Figma 31:766 */
    s_screen = screen;
#if CONFIG_MIKA_BATTERY
    s_percent = -1;
#endif
#if CONFIG_MIKA_MESSAGES
    s_unread = 0;
#endif
#if CONFIG_MIKA_WIFI
    s_wifi_shown = UI_QUICK_WIFI_DISCONNECTED;
#endif
#if CONFIG_MIKA_MUSIC
    show_music();
#else
    show_radio(UI_RADIO_STOPPED);
#endif
}

static void destroy(void)
{
    stop_dots();
}

const ui_screen_t ui_NowPlayingScreen = {
    .name = "NowPlayingScreen",
    .create = create,
    .destroy = destroy,
};
