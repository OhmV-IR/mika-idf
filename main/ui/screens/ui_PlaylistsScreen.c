/* Figma: PlaylistsScreen 129:271, drawn with three playlists. A playlist is a folder of the SD card.
 *
 * There can be hundreds of folders, so there are only objects for the rows near the screen, and no more than there are
 * folders. They move along as the list scrolls. LVGL's coordinates end at 8191, so the list also covers only a window of
 * WINDOW rows at a time, which follows once the list stops. */
#include "../ui.h"

#include <stdlib.h>
#include <string.h>

#define PITCH       64   /* From one row to the next */
#define ROWS        7    /* As many as can be on the screen, also partly */
#define WINDOW      96
#define ROW_TOP     85   /* Of the first row. Its middle is that of the first dot */
#define ROW_X       30
#define ROW_WIDTH   312
#define LIST_HEIGHT 370  /* To the bottom of the mascot, so that three playlists do not scroll */
#define NAME_X      80
#define NAME_WIDTH  262
#define BUBBLE_X    194  /* Left of the speech bubble */
#define NONE        UINT32_MAX
#define NAME_FONT   (&ui_font_mogra_17_spaced)

typedef struct {
    lv_obj_t * row;
    lv_obj_t * dot;
    lv_obj_t * box;    /* The name's text layer */
    lv_obj_t * name;
    uint32_t index;    /* Of the playlist it shows, or NONE */
} row_t;

/* All valid only while the screen is open */
static lv_obj_t * s_list;
static lv_obj_t * s_end;                    /* Makes the list as long as it is */
static lv_obj_t * s_mascot, * s_bubble, * s_speech;
static lv_obj_t * s_message, * s_message_title, * s_message_text;
static row_t s_rows[ROWS];                  /* The first s_made of them exist */
static uint32_t s_made;
static ui_playlist_t * s_playlists;         /* One block, with the names behind them */
static uint32_t s_count, s_base;            /* s_base: the first of the window */
static uint32_t s_playing;
static uint32_t s_pressed;                  /* The playlist under the finger when it went down */
static bool s_name_beside;                  /* The last name is short enough to be next to the speech bubble */
static bool s_scanning, s_moving;

/* Shows which row is that of the playlist in use */
static void mark(const row_t * row)
{
    const bool marked = row->index != NONE && s_playlists[row->index].id == s_playing;
    lv_obj_set_style_bg_color(row->dot, marked ? ui_colors.text_blue : ui_colors.accent_mid, 0);
    lv_obj_set_style_text_color(row->row, marked ? ui_colors.text_blue : ui_colors.text, 0);
}

static lv_coord_t name_width(const char * name)
{
    return lv_txt_get_width(name, (uint32_t)strlen(name), NAME_FONT, 0, LV_TEXT_FLAG_NONE);
}

/* How far the list scrolls, which is also how far the mascot and the bubble are below where Figma has them: beside the
 * third row, or a row lower if the name there would run into the bubble */
static lv_coord_t furthest(void)
{
    const uint32_t rows = LV_MIN(s_count - s_base, WINDOW);
    if(rows < 3) return 0;
    lv_coord_t end = (lv_coord_t)((rows - 3) * PITCH);
    if(s_base + rows == s_count && !s_name_beside) end += PITCH;
    return end;
}

/* The last row, when the bubble is next to it */
static bool is_beside(uint32_t index)
{
    return index == s_count - 1 && s_count >= 3 && s_name_beside;
}

/* The text of a row, placed as Figma has it: the first one, one of one line and one of two */
static void fill(row_t * row, uint32_t index)
{
    const char * name = s_playlists[index].name;
    const lv_coord_t line = NAME_FONT->line_height;
    lv_point_t size;
    lv_txt_get_size(&size, name, NAME_FONT, 0, 0, NAME_WIDTH, LV_TEXT_FLAG_NONE);
    const bool two = size.y > line;
    const bool first = index == 0 && !two && name_width(name) <= 117;
    const bool beside = is_beside(index);

    const lv_coord_t x = first ? 87 : NAME_X;
    const lv_coord_t y = first ? 21 : two ? 13 : 25;
    const lv_coord_t width = first ? 117 : beside ? 177 : NAME_WIDTH;
    lv_obj_set_pos(row->box, x - ROW_X, y);
    lv_obj_set_size(row->box, width, first ? 30 : two ? 35 : 27);
    lv_obj_set_size(row->name, width, two ? 2 * line : line);  /* Before the text, which gets dots if it is longer */
    lv_label_set_text(row->name, name);
    /* Or a tap on the bubble would play the name beside it */
    lv_obj_set_width(row->row, beside ? BUBBLE_X - ROW_X : ROW_WIDTH);
    row->index = index;
    mark(row);
}

/* Gives the rows near the screen their playlists and places */
static void place_rows(void)
{
    const int32_t scrolled = lv_obj_get_scroll_y(s_list);
    /* The row at the top, rounded down also above the window */
    int32_t first = (int32_t)s_base + (scrolled - ROW_TOP + 1000 * PITCH) / PITCH - 1000;
    first = LV_CLAMP(0, first, LV_MAX(0, (int32_t)s_count - ROWS));

    for(uint32_t index = (uint32_t)first; index < (uint32_t)first + ROWS; index++) {
        row_t * row = &s_rows[index % ROWS];
        if(index % ROWS >= s_made) continue;  /* Fewer playlists than there can be rows */
        if(index >= s_count) {
            lv_obj_add_flag(row->row, LV_OBJ_FLAG_HIDDEN);
            row->index = NONE;
            continue;
        }
        if(row->index != index) fill(row, index);
        const int32_t y = ROW_TOP + ((int32_t)index - (int32_t)s_base) * PITCH;
        /* Rows move to the right above the first place and below the third, to stay inside the round glass. Not downwards
         * if the bubble is beside the row */
        const int32_t top = y - scrolled;
        const int32_t below = is_beside(index) ? 0 : top - (ROW_TOP + 2 * PITCH);
        const int32_t outside = LV_MAX(ROW_TOP - top, below);
        lv_obj_set_pos(row->row, (lv_coord_t)(ROW_X + LV_CLAMP(0, outside, PITCH) / 2), (lv_coord_t)y);
        lv_obj_clear_flag(row->row, LV_OBJ_FLAG_HIDDEN);
    }
}

static void set_visible(lv_obj_t * obj, bool visible)
{
    if(visible) lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

static void open_now_playing(void)
{
    /* This should open ui_NowPlayingScreen, the home screen, once it exists. Until then it goes back. */
    ui_back();
}

/* The list can change under a finger: a release plays what was there when the finger went down, or nothing */
static void on_row(lv_event_t * e)
{
    const row_t * row = lv_event_get_user_data(e);
    const uint32_t shown = row->index == NONE ? UI_NO_PLAYLIST : s_playlists[row->index].id;
    if(lv_event_get_code(e) == LV_EVENT_PRESSED) {
        s_pressed = shown;
    }
    else if(shown != UI_NO_PLAYLIST && shown == s_pressed) {
        ui_event_play_playlist(shown);
        open_now_playing();  /* The screen may be gone now */
    }
}

static lv_obj_t * add_plain(lv_obj_t * parent)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

static void add_row(void)
{
    static const char * const DOT_NAMES[] = { "PlaylistIcon1", "PlaylistIcon2", "PlaylistIcon3" };
    static const char * const TEXT_NAMES[] = { "PlaylistName1", "PlaylistName2", "PlaylistName3" };

    row_t * row = &s_rows[s_made];
    row->index = NONE;
    row->row = add_plain(s_list);
    lv_obj_add_flag(row->row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_OVERFLOW_VISIBLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(row->row, ROW_WIDTH, PITCH);
    lv_obj_add_style(row->row, &ui_style_text_label, 0);  /* The name takes its font and colour from the row */
    lv_obj_set_style_text_font(row->row, NAME_FONT, 0);
    lv_obj_set_style_radius(row->row, 28, 0);
    lv_obj_set_style_bg_color(row->row, ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_opa(row->row, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_add_event_cb(row->row, on_row, LV_EVENT_PRESSED, row);
    lv_obj_add_event_cb(row->row, on_row, LV_EVENT_CLICKED, row);

    /* Figma 41:3717, 41:3721, 41:3723 */
    row->dot = add_plain(row->row);
    lv_obj_set_pos(row->dot, 46 - ROW_X, 106 - ROW_TOP);
    lv_obj_set_size(row->dot, 23, 23);
    lv_obj_set_style_radius(row->dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(row->dot, LV_OPA_COVER, 0);

    /* Figma 41:3725, 41:3726, 46:198 */
    row->box = add_plain(row->row);
    lv_obj_add_flag(row->box, LV_OBJ_FLAG_OVERFLOW_VISIBLE);  /* Two lines are a little taller than in Figma */
    row->name = lv_label_create(row->box);
    lv_label_set_long_mode(row->name, LV_LABEL_LONG_DOT);

    if(s_made < 3) {
        UI_NAME(row->dot, DOT_NAMES[s_made]);
        UI_NAME(row->box, TEXT_NAMES[s_made]);
    }
    LV_UNUSED(DOT_NAMES);
    LV_UNUSED(TEXT_NAMES);
    s_made++;
}

/* Everything that depends on the playlists or on where the window is */
static void show(void)
{
    const lv_coord_t end = furthest();
    const bool at_end = s_base + WINDOW >= s_count;
    lv_obj_set_y(s_end, (lv_coord_t)(LIST_HEIGHT - 1 + end));
    lv_obj_set_y(s_mascot, (lv_coord_t)(290 + end));
    lv_obj_set_y(s_bubble, (lv_coord_t)(216 + end));
    lv_obj_set_y(s_speech, (lv_coord_t)(244 + end));
    set_visible(s_mascot, at_end);
    set_visible(s_bubble, at_end && s_count > 0);
    set_visible(s_speech, at_end && s_count > 0);

    set_visible(s_message, s_count == 0);
    lv_label_set_text(s_message_title, s_scanning ? "Looking for music..." : "No music yet");
    set_visible(s_message_text, !s_scanning);

    while(s_made < LV_MIN(s_count, ROWS)) add_row();
    for(uint32_t i = 0; i < s_made; i++) s_rows[i].index = NONE;
    place_rows();
}

static void on_scroll(lv_event_t * e)
{
    LV_UNUSED(e);
    place_rows();
}

/* Moves the window so that what is on the screen is in its middle. The rows stay where they are on the screen */
static void on_scroll_end(lv_event_t * e)
{
    LV_UNUSED(e);
    if(s_moving || s_count <= WINDOW) return;
    const int32_t scrolled = lv_obj_get_scroll_y(s_list);
    const int32_t base = LV_CLAMP(0, (int32_t)s_base + scrolled / PITCH - WINDOW / 2, (int32_t)s_count - WINDOW);
    if(base == (int32_t)s_base) return;

    const int32_t to = scrolled + ((int32_t)s_base - base) * PITCH;
    s_moving = true;  /* Scrolling sends this event again */
    s_base = (uint32_t)base;
    show();
    lv_obj_update_layout(s_list);
    lv_obj_scroll_to_y(s_list, (lv_coord_t)to, LV_ANIM_OFF);
    s_moving = false;
}

static bool is_same(const ui_playlist_t * playlists, uint32_t count)
{
    if(count != s_count) return false;
    for(uint32_t i = 0; i < count; i++) {
        if(playlists[i].id != s_playlists[i].id || strcmp(playlists[i].name, s_playlists[i].name) != 0) return false;
    }
    return true;
}

static void keep(const ui_playlist_t * playlists, uint32_t count)
{
    size_t size = count * sizeof(ui_playlist_t);
    for(uint32_t i = 0; i < count; i++) size += strlen(playlists[i].name) + 1;

    ui_playlist_t * copy = count ? malloc(size) : NULL;
    if(count && !copy) {
        UI_ERROR("No memory for %u playlists", (unsigned)count);
        count = 0;
    }
    char * name = (char *)(copy + count);
    for(uint32_t i = 0; i < count; i++) {
        const size_t length = strlen(playlists[i].name) + 1;
        memcpy(name, playlists[i].name, length);
        copy[i].id = playlists[i].id;
        copy[i].name = name;
        name += length;
    }
    free(s_playlists);
    s_playlists = copy;
    s_count = count;
}

void ui_PlaylistsScreen_set(const ui_playlist_t * playlists, uint32_t count, bool scanning)
{
    if(!ui_is_open(&ui_PlaylistsScreen)) return;
    if(scanning == s_scanning && is_same(playlists, count)) return;
    s_scanning = scanning;
    keep(playlists, count);
    s_name_beside = s_count > 0 && name_width(s_playlists[s_count - 1].name) <= BUBBLE_X - NAME_X;
    s_base = LV_MIN(s_base, s_count > WINDOW ? s_count - WINDOW : 0);
    show();

    /* A shorter list must not stay scrolled past its end */
    lv_obj_update_layout(s_list);
    if(lv_obj_get_scroll_y(s_list) > furthest()) lv_obj_scroll_to_y(s_list, furthest(), LV_ANIM_OFF);
}

void ui_PlaylistsScreen_set_playing(uint32_t playlist)
{
    if(!ui_is_open(&ui_PlaylistsScreen) || playlist == s_playing) return;
    s_playing = playlist;
    for(uint32_t i = 0; i < s_made; i++) mark(&s_rows[i]);
}

static lv_obj_t * add_picture(const lv_img_dsc_t * image, int x)
{
    lv_obj_t * picture = lv_img_create(s_list);
    lv_img_set_src(picture, image);
    lv_obj_set_x(picture, (lv_coord_t)x);
    return picture;
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_count = s_base = s_made = 0;
    s_playing = UI_NO_PLAYLIST;
    s_scanning = true;  /* Until ui_PlaylistsScreen_set says otherwise */
    s_moving = false;

    s_list = add_plain(screen);
    lv_obj_add_flag(s_list, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_list, LV_HOR_RES, LIST_HEIGHT);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(s_list, on_scroll, LV_EVENT_SCROLL, NULL);
    lv_obj_add_event_cb(s_list, on_scroll_end, LV_EVENT_SCROLL_END, NULL);

    s_end = add_plain(s_list);
    lv_obj_set_size(s_end, 1, 1);

    /* Figma 58699:243 */
    s_mascot = add_picture(&ui_img_mascot_playlists, 129);
    UI_NAME(s_mascot, "Mascot");

    /* Figma 58699:244 */
    s_bubble = add_picture(&ui_img_bubble_playlists, BUBBLE_X);
    UI_NAME(s_bubble, "SpeechBubble");

    /* Figma 117:222 */
    lv_obj_t * speech = ui_add_text(s_list, &ui_style_text_label, "That\xE2\x80\x99s the perfect one! ", 210, 244, 118, 50);
    lv_obj_add_style(speech, &ui_style_text_black, 0);
    lv_obj_set_style_text_font(speech, NAME_FONT, 0);
    lv_obj_set_width(speech, 118);
    s_speech = lv_obj_get_parent(speech);
    UI_NAME(s_speech, "SpeechText");

    /* Not in Figma: why there are no playlists */
    s_message = add_plain(s_list);
    lv_obj_set_pos(s_message, 50, 110);
    lv_obj_set_size(s_message, 260, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_message, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_message, 12, 0);
    lv_obj_set_style_text_align(s_message, LV_TEXT_ALIGN_CENTER, 0);
    s_message_title = lv_label_create(s_message);
    lv_obj_add_style(s_message_title, &ui_style_text_label, 0);
    lv_obj_set_style_text_font(s_message_title, &ui_font_mogra_23, 0);
    lv_obj_set_width(s_message_title, lv_pct(100));
    s_message_text = lv_label_create(s_message);
    lv_obj_add_style(s_message_text, &ui_style_text_label, 0);
    lv_obj_add_style(s_message_text, &ui_style_text_black, 0);
    lv_obj_set_width(s_message_text, lv_pct(100));
    lv_label_set_text(s_message_text, "Add songs to an SD card and put it in the speaker.");

    show();
}

static void destroy(void)
{
    free(s_playlists);
    s_playlists = NULL;
    s_count = 0;
}

const ui_screen_t ui_PlaylistsScreen = {
    .name = "PlaylistsScreen",
    .create = create,
    .destroy = destroy,
};
