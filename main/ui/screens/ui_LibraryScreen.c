/* Figma: LibraryScreen 58759:744 (list), 58764:786 (scrolled), 58764:814 (folder), 58759:773 (scanning-list),
 * 58759:800 (scanning), 58759:805 (empty), 58759:812 (letters) and 58759:872 (actions). Rows are SongRow 58759:743.
 *
 * There can be thousands of songs, so there are only objects for the rows near the screen, which move along as the list
 * scrolls, and the screen asks for a song only when a row shows it. LVGL's coordinates end at 8191, so the list also
 * covers only a window of WINDOW rows at a time, which follows once the list stops.
 *
 * The letters and "Play next" are part of the screen. Each takes the place of the list, which is made again afterwards. */
#include "../ui.h"

#include <string.h>

#define PITCH       64   /* From one row to the next */
#define ROW_HEIGHT  56
#define ROW_X       44
#define ROW_WIDTH   272
#define ROW_PAD     20   /* Of ui_style_row */
#define TEXT_X      37   /* Of the texts beside the icon of the playing song */
#define TEXT_WIDTH  195
#define LIST_TOP    56   /* Of the first row. Rows above it, and below LIST_BOTTOM, move to the right */
#define LIST_BOTTOM 304  /* The last row ends here. So does the list, when there is the A-Z button below it */
#define MOST_SHIFT  64
#define ROWS        7    /* As many as can be on the screen, also partly */
#define WINDOW      96

typedef enum { VIEW_LIST, VIEW_LETTERS, VIEW_ACTIONS } view_t;

/* What the list view shows */
typedef enum { SHOWS_NOTHING, SHOWS_SCANNING, SHOWS_EMPTY, SHOWS_SONGS, SHOWS_SONGS_AND_JUMP } shows_t;

typedef struct {
    lv_obj_t * row, * icon, * title, * artist;
    int index;     /* In the list, of the song it shows, or -1 */
    uint32_t id;   /* Of that song, or 0 */
    int name;      /* The UI_NAME it has, or -1 */
} row_t;

/* Where a list was left: the song at the top, and how far it was scrolled past. All zero for the top of the list */
typedef struct {
    uint32_t song;
    int index;
    int offset;
} place_t;

/* Kept while the screen is closed */
static place_t s_places[2];  /* Of all songs, and of the folder */
static uint32_t s_folder;
static char s_folder_name[96];
static uint32_t s_playing;

/* Valid only while the screen is open */
static lv_obj_t * s_root, * s_list, * s_title, * s_end;  /* s_end makes the list as long as it is */
static row_t s_rows[ROWS];                               /* The first s_made of them exist */
static int s_made;
static bool s_in_folder, s_scanning, s_moving;
static view_t s_view;
static shows_t s_shows;
static int s_count, s_base;                              /* s_base: the first song of the window */
static uint32_t s_pressed;                               /* The song under the finger when it went down, or 0 */
static const lv_obj_t * s_stopped_on;                    /* What the finger that stopped the moving list came down on */
static uint32_t s_chosen;                                /* The song of "Play next" */

static void close_panel(void);
static void open_actions(const row_t * row);

static uint32_t playlist(void)
{
    return s_in_folder ? s_folder : UI_ALL_SONGS;
}

static place_t * place(void)
{
    return &s_places[s_in_folder];
}

/* Copies as much as fits, and no part of a character */
static void copy(char * to, size_t size, const char * from)
{
    size_t length = strlen(from);
    if(length >= size) {
        length = size - 1;
        while(length > 0 && ((uint8_t)from[length] & 0xC0) == 0x80) length--;
    }
    memcpy(to, from, length);
    to[length] = '\0';
}

static void set_visible(lv_obj_t * obj, bool visible)
{
    if(visible) lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

/* ---- Making widgets ---- */
static lv_obj_t * add_plain(lv_obj_t * parent)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

/* As much of the text as fits in one line of the label, with dots if that is not all. LVGL's LV_LABEL_LONG_DOT would
 * leave out whole words. Set the label's width and font first */
static void set_line(lv_obj_t * label, const char * text)
{
    char line[160];  /* Far more than shows, and room for the dots */
    copy(line, sizeof(line) - 3, text);
    const lv_font_t * font = lv_obj_get_style_text_font(label, 0);
    const lv_coord_t width = (lv_coord_t)(lv_obj_get_style_width(label, 0) - lv_obj_get_style_pad_left(label, 0) -
                                          lv_obj_get_style_pad_right(label, 0));
    const lv_coord_t dots = lv_txt_get_width("...", 3, font, 0, LV_TEXT_FLAG_NONE);
    lv_coord_t used = 0;
    uint32_t at = 0, cut = 0;  /* cut: the end of what fits with the dots after it */
    while(line[at] != '\0') {
        const uint32_t letter = _lv_txt_encoded_next(line, &at);
        uint32_t after = at;
        used = (lv_coord_t)(used + lv_font_get_glyph_width(font, letter, _lv_txt_encoded_next(line, &after)));
        if(used + dots <= width) cut = at;
        if(used > width) {
            memcpy(line + cut, "...", 4);
            break;
        }
    }
    lv_label_set_text(label, line);
}

/* A text of one line, or of the lines it has */
static lv_obj_t * add_text(lv_obj_t * parent, lv_style_t * style, const char * text, int x, int y, int width, int height)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_CLIP);
    lv_obj_set_pos(label, (lv_coord_t)x, (lv_coord_t)y);
    lv_obj_set_size(label, (lv_coord_t)width, (lv_coord_t)height);
    lv_label_set_text(label, text);
    return label;
}

/* UI_NAME is nothing in normal firmware, and its arguments with it, so nothing may be made inside one */

/* A pill with a text. blue: dark with a light text, otherwise light with a dark one */
static lv_obj_t * add_button(lv_obj_t * parent, int x, int y, int width, int height, bool blue, lv_event_cb_t clicked,
                             const char * name)
{
    lv_obj_t * button = add_plain(parent);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_set_pos(button, (lv_coord_t)x, (lv_coord_t)y);
    lv_obj_set_size(button, (lv_coord_t)width, (lv_coord_t)height);
    lv_obj_set_style_radius(button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(button, blue ? ui_colors.text_blue : ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
    if(blue) lv_obj_set_style_bg_opa(button, LV_OPA_80, LV_STATE_PRESSED);
    else lv_obj_add_style(button, &ui_style_row_pressed, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
    UI_NAME(button, name);
    return button;
}

/* The text of a button, y px below its top */
static void add_button_text(lv_obj_t * button, lv_style_t * style, const char * text, int y, int height, bool blue,
                            const char * name)
{
    lv_obj_t * label = add_text(button, style, text, 0, y, lv_obj_get_style_width(button, 0), height);
    lv_obj_set_style_text_color(label, blue ? ui_colors.background : ui_colors.text, 0);
    UI_NAME(label, name);
}

/* ---- Rows ---- */

/* Shows whether the row's song is the one that plays */
static void mark(const row_t * row)
{
    const bool playing = row->id != 0 && row->id == s_playing;
    const bool artist = lv_label_get_text(row->artist)[0] != '\0';
    const lv_coord_t x = playing ? TEXT_X : 0;
    set_visible(row->icon, playing);
    set_visible(row->artist, artist);
    lv_obj_set_pos(row->title, x, artist ? 7 : 16);  /* In the middle without an artist */
    lv_obj_set_pos(row->artist, x, 31);
    lv_obj_set_style_text_color(row->title, playing ? ui_colors.text_blue : ui_colors.text, 0);
}

static void fill(row_t * row, int index)
{
    ui_song_t song;
    const bool found = ui_event_song(index, &song);
    row->index = index;
    row->id = found ? song.id : 0;
    set_line(row->title, found ? song.title : "");
    set_line(row->artist, found ? song.artist : "");
    mark(row);
}

static void on_row(lv_event_t * e)
{
    const row_t * row = lv_event_get_user_data(e);
    if(lv_event_get_code(e) == LV_EVENT_PRESSED) {
        /* A finger that stops the list, or comes down while it springs back from its end, chooses no song */
        const bool moving = s_stopped_on == row->row || lv_anim_get(s_list, NULL) != NULL;
        s_stopped_on = NULL;
        s_pressed = moving ? 0 : row->id;
        return;
    }
    /* The list can change under a finger: it acts on what was there when the finger went down, or does nothing */
    if(row->id == 0 || row->id != s_pressed) return;
    if(lv_event_get_code(e) == LV_EVENT_LONG_PRESSED) {
        open_actions(row);  /* The row is gone now */
    }
    else {
        ui_event_song_play(playlist(), row->id);
        ui_open(&ui_NowPlayingScreen);  /* The screen may be gone now */
    }
}

static void add_row(void)
{
    row_t * row = &s_rows[s_made++];
    row->index = -1;
    row->id = 0;
    row->name = -1;
    row->row = add_plain(s_list);
    lv_obj_add_flag(row->row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_style(row->row, &ui_style_row, 0);
    lv_obj_add_style(row->row, &ui_style_row_pressed, LV_STATE_PRESSED);
    lv_obj_set_size(row->row, ROW_WIDTH, ROW_HEIGHT);
    lv_obj_add_event_cb(row->row, on_row, LV_EVENT_PRESSED, row);
    lv_obj_add_event_cb(row->row, on_row, LV_EVENT_SHORT_CLICKED, row);
    lv_obj_add_event_cb(row->row, on_row, LV_EVENT_LONG_PRESSED, row);

    row->icon = lv_img_create(row->row);
    lv_img_set_src(row->icon, &ui_img_playing);
    lv_obj_set_style_img_recolor(row->icon, ui_colors.text_blue, 0);
    lv_obj_set_style_img_recolor_opa(row->icon, LV_OPA_COVER, 0);
    lv_obj_add_flag(row->icon, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_pos(row->icon, 0, (ROW_HEIGHT - 27) / 2);

    row->title = add_text(row->row, &ui_style_text_key, "", 0, 7, TEXT_WIDTH, ui_font_mogra_20.line_height);
    row->artist = add_text(row->row, &ui_style_text_small, "", 0, 31, TEXT_WIDTH, ui_font_mogra_15.line_height);
    lv_obj_set_style_text_font(row->artist, &ui_font_mogra_15, 0);
    lv_obj_t * const texts[] = {row->title, row->artist};
    for(int i = 0; i < 2; i++) {
        lv_obj_add_flag(texts[i], LV_OBJ_FLAG_IGNORE_LAYOUT);
        lv_obj_set_style_text_align(texts[i], LV_TEXT_ALIGN_LEFT, 0);
    }
}

/* Gives the rows near the screen their songs and places */
static void place_rows(void)
{
    static const char * const NAMES[ROWS] = {"SongRow", "SongRow #2", "SongRow #3", "SongRow #4", "SongRow #5",
                                             "SongRow #6", "SongRow #7"};
    const int32_t scrolled = lv_obj_get_scroll_y(s_list);
    /* The row at the top, rounded down also above the window */
    int32_t first = s_base + (scrolled - LIST_TOP + 1000 * PITCH) / PITCH - 1000;
    first = LV_CLAMP(0, first, LV_MAX(0, s_count - ROWS));

    int name = 0;  /* The rows on the screen are named from the top */
    for(int32_t index = first; index < first + ROWS; index++) {
        if(index % ROWS >= s_made) continue;  /* Fewer songs than there can be rows */
        row_t * row = &s_rows[index % ROWS];
        if(index >= s_count) {
            set_visible(row->row, false);
            row->index = -1;
            row->id = 0;
            continue;
        }
        if(row->index != index) fill(row, index);
        const int32_t y = LIST_TOP + (index - s_base) * PITCH;
        const int32_t top = y - scrolled;
        const int32_t outside = LV_MAX(LIST_TOP - top, top + ROW_HEIGHT - LIST_BOTTOM);
        lv_obj_set_pos(row->row, (lv_coord_t)(ROW_X + LV_CLAMP(0, outside, MOST_SHIFT)), (lv_coord_t)y);
        set_visible(row->row, true);
        if(top < LV_VER_RES && top + ROW_HEIGHT > 0 && name < ROWS) {
            if(row->name != name) {
                UI_NAME(row->row, NAMES[name]);
                row->name = name;
            }
            name++;
        }
    }
    LV_UNUSED(NAMES);
}

/* ---- Scrolling ---- */
static lv_coord_t list_height(void)
{
    return s_shows == SHOWS_SONGS_AND_JUMP ? LIST_BOTTOM : LV_VER_RES;
}

/* How far down the list is, in px */
static lv_coord_t length(void)
{
    const int rows = LV_MIN(s_count - s_base, WINDOW);
    lv_coord_t end = (lv_coord_t)(LIST_TOP + rows * PITCH - (PITCH - ROW_HEIGHT));
    if(s_base + WINDOW >= s_count) end += (lv_coord_t)(list_height() - LIST_BOTTOM);  /* So the last row ends there */
    return end;
}

/* Moves the window, and fills the rows again */
static void set_window(int base)
{
    s_base = base;
    lv_obj_set_y(s_end, (lv_coord_t)(length() - 1));
    set_visible(s_title, base == 0);  /* It scrolls with the rows */
    for(int i = 0; i < s_made; i++) s_rows[i].index = -1;
    lv_obj_update_layout(s_list);
}

static int base_for(int index)
{
    return LV_CLAMP(0, index - WINDOW / 2, LV_MAX(0, s_count - WINDOW));
}

/* to: as if the window were the whole list. Goes no further than the list does */
static void scroll_to(int32_t to)
{
    s_moving = true;  /* Scrolling ends at once, which must not move the window */
    set_window(base_for(to / PITCH));
    const int32_t furthest = LV_MAX(0, length() - list_height());
    lv_obj_scroll_to_y(s_list, (lv_coord_t)LV_CLAMP(0, to - s_base * PITCH, furthest), LV_ANIM_OFF);
    place_rows();
    s_moving = false;
}

static int32_t scrolled(void)
{
    return LV_MAX(0, s_base * PITCH + lv_obj_get_scroll_y(s_list));
}

/* Remembers where the list is. The song at the top stays there when others come or go */
static void keep_place(void)
{
    if(!s_list) return;
    const int32_t y = scrolled();
    ui_song_t song;
    /* At the top it stays at the top, also when songs come in above the first */
    const uint32_t top = y > 0 && ui_event_song(y / PITCH, &song) ? song.id : 0;
    *place() = (place_t) {top, (int)(y / PITCH), (int)(y % PITCH)};
}

static void restore_place(void)
{
    const place_t kept = *place();
    int index = kept.song ? ui_event_song_position(kept.song) : -1;
    if(index < 0) index = LV_MIN(kept.index, s_count - 1);  /* The same place, at the top or if the song is gone */
    scroll_to(index * PITCH + kept.offset);
}

static void on_scroll(lv_event_t * e)
{
    LV_UNUSED(e);
    if(!s_moving) place_rows();
}

/* Moves the window so that what is on the screen is in its middle. The rows stay where they are on the screen */
static void on_scroll_end(lv_event_t * e)
{
    LV_UNUSED(e);
    /* When a finger stops the list, LVGL sends this just before it tells the row that it is pressed */
    const lv_indev_t * touch = lv_indev_get_act();
    s_stopped_on = touch && touch->proc.state == LV_INDEV_STATE_PRESSED ? lv_indev_get_obj_act() : NULL;
    if(s_moving || s_count <= WINDOW) return;
    const int32_t y = scrolled();
    if(base_for(y / PITCH) != s_base) scroll_to(y);
}

/* ---- The list, or why there is none ---- */
static void clear(void)
{
    s_list = s_title = s_end = NULL;
    s_stopped_on = NULL;
    s_made = 0;
    s_shows = SHOWS_NOTHING;
    lv_obj_clean(s_root);
}

/* The title of the frames without a list */
static const char * title_text(void)
{
    if(s_in_folder) return s_folder_name;
    return s_shows != SHOWS_SCANNING && s_scanning ? "Scanning..." : "Songs";
}

static void add_title(lv_obj_t * parent, int x, int width)
{
    s_title = add_text(parent, &ui_style_text_title, "", x, 15, width, ui_font_mogra_28.line_height);
    lv_obj_set_style_pad_hor(s_title, 3, 0);  /* A long name is cut where Figma cuts it, a little inside the layer */
    set_line(s_title, title_text());
    UI_NAME(s_title, "Title");
}

static void set_title(void)
{
    const bool wide = !s_in_folder && s_scanning;  /* "Scanning..." */
    lv_obj_set_x(s_title, wide ? 90 : 110);
    lv_obj_set_width(s_title, wide ? 180 : 140);
    set_line(s_title, title_text());
}

#if CONFIG_MIKA_UPLOAD
static void on_add_songs(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_UploadScreen);
}
#endif

static void build_message(void)
{
    const bool scanning = s_shows == SHOWS_SCANNING;
    add_title(s_root, 60, 240);

    /* Figma 58759:803, 58759:808 */
    lv_obj_t * mascot = lv_img_create(s_root);
    lv_img_set_src(mascot, &ui_img_mascot4);
    lv_obj_set_pos(mascot, 135, scanning ? 68 : 50);
    UI_NAME(mascot, "Mascot");

    /* Figma 58759:804, 58759:809 */
#if CONFIG_MIKA_UPLOAD
    const char * empty = "No songs yet.\nAdd them from\nthe upload page.";
#else
    const char * empty = "No songs yet.\nPut some on\nthe SD card.";
#endif
    const char * text = scanning ? "Looking for songs\non the SD card..." : empty;
    lv_obj_t * message = add_text(s_root, &ui_style_text_body, text, 40, scanning ? 190 : 156, 280, scanning ? 54 : 81);
    UI_NAME(message, "Message");
    LV_UNUSED(message);

#if CONFIG_MIKA_UPLOAD
    if(!scanning) {
        /* Figma 58759:810, 58759:811 */
        lv_obj_t * button = add_button(s_root, 105, 252, 150, 48, true, on_add_songs, "MainButton");
        add_button_text(button, &ui_style_text_key, "Add songs", 12, 24, true, "MainLabel");
    }
#endif
}

static void on_jump(lv_event_t * e);

static void build_list(void)
{
    s_list = add_plain(s_root);
    lv_obj_add_flag(s_list, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_list, LV_HOR_RES, list_height());
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(s_list, on_scroll, LV_EVENT_SCROLL, NULL);
    lv_obj_add_event_cb(s_list, on_scroll_end, LV_EVENT_SCROLL_END, NULL);
    UI_NAME(s_list, "List");  /* Figma 58759:746 */

    s_end = add_plain(s_list);
    lv_obj_set_size(s_end, 1, 1);
    add_title(s_list, 110, 140);
    set_title();

    if(s_shows == SHOWS_SONGS_AND_JUMP) {
        /* Figma 58764:783, 58764:784 */
        lv_obj_t * jump = add_button(s_root, 132, 308, 96, 44, true, on_jump, "JumpButton");
        add_button_text(jump, &ui_style_text_key, "A-Z", 10, 24, true, "LetterLabel");
    }
}

/* Whether a finger is on something of the screen, such as a list that it drags or has just stopped. Not when it is on
 * the empty screen, or on an overlay or message above it */
static bool finger_on_something(void)
{
    for(lv_indev_t * indev = lv_indev_get_next(NULL); indev; indev = lv_indev_get_next(indev)) {
        const lv_obj_t * obj = indev->proc.types.pointer.act_obj;
        while(obj && lv_obj_get_parent(obj) != s_root) obj = lv_obj_get_parent(obj);
        if(obj) return true;
    }
    return false;
}

/* Shows the s_count songs there are now, where the list was */
static void show_list(void)
{
    const shows_t shows = s_count == 0 ? (s_scanning ? SHOWS_SCANNING : SHOWS_EMPTY)
                          : s_in_folder || s_scanning ? SHOWS_SONGS : SHOWS_SONGS_AND_JUMP;
    /* What is there stays, so that a finger on the list keeps scrolling it while songs are found */
    if(shows != s_shows) {
        if(finger_on_something()) ui_ignore_touch();  /* Or it would press what appears under it */
        clear();
        s_shows = shows;
        if(shows == SHOWS_SCANNING || shows == SHOWS_EMPTY) build_message();
        else build_list();
    }
    if(!s_list) return;
    set_title();
    while(s_made < LV_MIN(s_count, ROWS)) add_row();
    restore_place();
}

/* ---- "Jump to" ---- */
static void on_cancel(lv_event_t * e)
{
    LV_UNUSED(e);
    close_panel();
}

static void on_letter(lv_event_t * e)
{
    const int letter = (int)lv_obj_get_index(lv_event_get_target(e));  /* The cells are in order */
    close_panel();  /* Lists the songs again, which may have changed */
    const int index = ui_event_song_letter(letter);
    if(s_list && index >= 0) scroll_to(index * PITCH);
}

/* The letter of the song at this place in the list */
static int letter_of(const int first[UI_SONG_LETTERS], int index)
{
    int letter = -1;
    for(int i = 0; i < UI_SONG_LETTERS; i++) {
        if(first[i] >= 0 && first[i] <= index) letter = i;
    }
    return letter;
}

static void build_letters(int top)
{
    static const char * const CELLS[UI_SONG_LETTERS] = {
        "LetterOther", "LetterA", "LetterB", "LetterC", "LetterD", "LetterE", "LetterF", "LetterG", "LetterH", "LetterI",
        "LetterJ", "LetterK", "LetterL", "LetterM", "LetterN", "LetterO", "LetterP", "LetterQ", "LetterR", "LetterS",
        "LetterT", "LetterU", "LetterV", "LetterW", "LetterX", "LetterY", "LetterZ", "LetterAfterZ"};
    static const char * const LABELS[UI_SONG_LETTERS] = {
        "LetterLabel", "LetterLabel #2", "LetterLabel #3", "LetterLabel #4", "LetterLabel #5", "LetterLabel #6",
        "LetterLabel #7", "LetterLabel #8", "LetterLabel #9", "LetterLabel #10", "LetterLabel #11", "LetterLabel #12",
        "LetterLabel #13", "LetterLabel #14", "LetterLabel #15", "LetterLabel #16", "LetterLabel #17", "LetterLabel #18",
        "LetterLabel #19", "LetterLabel #20", "LetterLabel #21", "LetterLabel #22", "LetterLabel #23", "LetterLabel #24",
        "LetterLabel #25", "LetterLabel #26", "LetterLabel #27", "LetterLabel #28"};

    int first[UI_SONG_LETTERS];
    for(int i = 0; i < UI_SONG_LETTERS; i++) first[i] = ui_event_song_letter(i);
    const int current = letter_of(first, top);

    /* Figma 58759:814 */
    lv_obj_t * heading = add_text(s_root, &ui_style_text_body, "Jump to", 60, 22, 240, ui_font_mogra_23.line_height);
    UI_NAME(heading, "Title");
    LV_UNUSED(heading);

    /* Figma 58759:815 */
    lv_obj_t * grid = add_plain(s_root);
    lv_obj_set_size(grid, LV_HOR_RES, LV_VER_RES);
    UI_NAME(grid, "LetterGrid");

    for(int i = 0; i < UI_SONG_LETTERS; i++) {
        /* Four in the first row, then six in each */
        const int x = i < 4 ? 86 + 48 * i : 38 + 48 * ((i - 4) % 6);
        const int y = i < 4 ? 58 : 106 + 48 * ((i - 4) / 6);
        char text[3];
        if(i == 0) copy(text, sizeof(text), "#");
        else if(i == UI_SONG_LETTERS - 1) copy(text, sizeof(text), "\xC3\x89");  /* E with an acute accent */
        else {
            text[0] = (char)('A' + i - 1);
            text[1] = '\0';
        }

        lv_obj_t * cell = add_plain(grid);
        lv_obj_add_flag(cell, LV_OBJ_FLAG_GESTURE_BUBBLE);
        lv_obj_set_pos(cell, (lv_coord_t)x, (lv_coord_t)y);
        lv_obj_set_size(cell, 44, 44);
        lv_obj_set_style_radius(cell, LV_RADIUS_CIRCLE, 0);
        UI_NAME(cell, CELLS[i]);
        lv_obj_t * label = add_text(cell, &ui_style_text_key, text, 0, 10, 44, ui_font_mogra_20.line_height);
        UI_NAME(label, LABELS[i]);

        if(first[i] < 0) {
            /* Not text_opa, which LVGL 8.3 applies to letters twice */
            lv_obj_set_style_text_color(label, lv_color_mix(ui_colors.text, ui_colors.background, LV_OPA_30), 0);
            continue;
        }
        lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(cell, i == current ? ui_colors.text_blue : ui_colors.accent_soft, 0);
        lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
        if(i == current) lv_obj_set_style_text_color(label, ui_colors.background, 0);
        else lv_obj_add_style(cell, &ui_style_row_pressed, LV_STATE_PRESSED);
        lv_obj_add_event_cb(cell, on_letter, LV_EVENT_CLICKED, NULL);
    }
    LV_UNUSED(CELLS);
    LV_UNUSED(LABELS);

    /* Figma 58759:870, 58759:871 */
    lv_obj_t * cancel = add_button(s_root, 130, 306, 100, 40, false, on_cancel, "CancelButton");
    add_button_text(cancel, &ui_style_text_key, "Cancel", 8, 24, false, "CancelLabel");
}

static void on_jump(lv_event_t * e)
{
    LV_UNUSED(e);
    keep_place();
    const int top = (int)(scrolled() / PITCH);
    s_view = VIEW_LETTERS;
    clear();  /* Also deletes the button that was tapped */
    build_letters(top);
}

/* ---- "Play next" ---- */
static void on_play_next(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_song_play_next(s_chosen);
    close_panel();
}

static void open_actions(const row_t * row)
{
    ui_song_t song;
    if(!ui_event_song(row->index, &song)) return;
    char title[160], artist[160];  /* The row's labels may end in dots already, which would leave less to show here */
    copy(title, sizeof(title), song.title);
    copy(artist, sizeof(artist), song.artist);
    s_chosen = row->id;

    keep_place();
    s_view = VIEW_ACTIONS;
    ui_ignore_touch();  /* The finger is still down, and lifting it must not press what appears under it */
    clear();

    /* Figma 58759:874 */
    lv_obj_t * mascot = lv_img_create(s_root);
    lv_img_set_src(mascot, &ui_img_mascot_settings);
    lv_obj_set_pos(mascot, 158, 28);
    UI_NAME(mascot, "Mascot");

    /* Figma 58759:875, 58759:876 */
    lv_obj_t * name = add_text(s_root, &ui_style_text_body, "", 40, 96, 280, ui_font_mogra_23.line_height);
    set_line(name, title);
    UI_NAME(name, "SongTitle");
    lv_obj_t * by = add_text(s_root, &ui_style_text_small, "", 40, 126, 280, ui_font_mogra_15.line_height);
    lv_obj_set_style_text_font(by, &ui_font_mogra_15, 0);
    set_line(by, artist);
    UI_NAME(by, "Artist");

    /* Figma 58759:877, 58759:878 */
    lv_obj_t * next = add_button(s_root, 72, 164, 216, 72, true, on_play_next, "PlayNextButton");
    add_button_text(next, &ui_style_text_body, "Play next", 23, 27, true, "PlayNextLabel");

    /* Figma 58759:879, 58759:880 */
    lv_obj_t * cancel = add_button(s_root, 105, 254, 150, 48, false, on_cancel, "CancelButton");
    add_button_text(cancel, &ui_style_text_key, "Cancel", 12, 24, false, "CancelLabel");
}

static void close_panel(void)
{
    s_view = VIEW_LIST;
    clear();
    s_count = ui_event_songs(playlist());
    show_list();
}

/* ---- From outside ---- */
static bool is_open(void)
{
    return ui_is_open(&ui_LibraryScreen) || ui_is_open(&ui_LibraryFolderScreen);
}

void ui_LibraryScreen_open_folder(uint32_t folder, const char * name)
{
    if(folder != s_folder) s_places[1] = (place_t) {0};
    s_folder = folder;
    copy(s_folder_name, sizeof(s_folder_name), name);
    ui_open(&ui_LibraryFolderScreen);
}

void ui_LibraryScreen_update(bool scanning)
{
    if(!is_open()) return;
    s_scanning = scanning;
    if(s_view != VIEW_LIST) return;  /* They are listed again when it closes */
    keep_place();                    /* Of the songs as they were */
    s_count = ui_event_songs(playlist());
    show_list();
}

void ui_LibraryScreen_set_playing(uint32_t song)
{
    if(song == s_playing) return;  /* The player says much else, and marking redraws the rows */
    s_playing = song;
    if(!is_open()) return;
    for(int i = 0; i < s_made; i++) mark(&s_rows[i]);
}

/* ---- The screen ---- */
static void build(lv_obj_t * screen, bool in_folder)
{
    UI_NAME(screen, "Background");
    s_root = screen;
    s_in_folder = in_folder;
    s_list = s_title = s_end = NULL;
    s_stopped_on = NULL;
    s_made = s_count = s_base = 0;
    s_view = VIEW_LIST;
    s_shows = SHOWS_NOTHING;
    s_moving = false;
    s_scanning = true;  /* Until ui_LibraryScreen_update says otherwise, which comes at once */
}

static void create_all(lv_obj_t * screen)
{
    build(screen, false);
}

static void create_folder(lv_obj_t * screen)
{
    build(screen, true);
}

static bool swipe(lv_dir_t direction)
{
    if(s_view == VIEW_LIST) return false;
    if(direction == LV_DIR_RIGHT) close_panel();  /* Goes back to the list, not to the screen before */
    return true;
}

static void destroy(void)
{
    keep_place();
    s_list = NULL;
    ui_event_songs_closed();
}

const ui_screen_t ui_LibraryScreen = {
    .name = "LibraryScreen",
    .create = create_all,
    .destroy = destroy,
    .swipe = swipe,
};

const ui_screen_t ui_LibraryFolderScreen = {
    .name = "LibraryFolderScreen",
    .create = create_folder,
    .destroy = destroy,
    .swipe = swipe,
};
