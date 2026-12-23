#include "../ui.h"

#include <string.h>

/* ---- Keys ----
 * The keys only show things. One invisible pad on top gets every touch and picks the nearest key, so the gaps between
 * keys and the space beside them count too. The finger can slide to another key before letting go. */
enum {
    CHARACTER_KEYS = 26,  /* Keys 0 to 25: rows of 10, 9 and 7 */
    KEY_SHIFT = CHARACTER_KEYS,
    KEY_DELETE,
    KEY_PAGE,
    KEY_SPACE,
    KEY_RETURN,
    KEY_COUNT,
    NO_KEY = -1
};

/* What the character keys type. Together these have every printable ASCII character except the space. */
typedef enum { PAGE_LOWER, PAGE_UPPER, PAGE_DIGITS, PAGE_SYMBOLS } page_t;
static const char * const CHARACTERS[] = {
    [PAGE_LOWER]   = "qwertyuiop" "asdfghjkl" "zxcvbnm",
    [PAGE_UPPER]   = "QWERTYUIOP" "ASDFGHJKL" "ZXCVBNM",
    [PAGE_DIGITS]  = "1234567890" "-/:;()$&@" ".,?!'\"_",
    [PAGE_SYMBOLS] = "[]{}#%^*+=" "|\\~<>`-&@" ".,?!'\"_",
};

typedef enum { SHIFT_OFF, SHIFT_ONCE, SHIFT_LOCKED } shift_t;

#define KEY_HEIGHT     48
#define DOUBLE_TAP_MS  400  /* A second tap on shift within this time locks it */
#define STICKY_PX      8    /* The finger must leave a key by this much to change to another, because it rolls */
#define REACH_PX       45   /* Letting go further than this above or below the keys types nothing */

#define PAD_TOP        80
#define PREVIEW_WIDTH  44
#define PREVIEW_HEIGHT 50
#define PREVIEW_MIN_X  52   /* Keeps the preview of the top row inside the round screen */

/* One dot for every character that fits, in UTF-8 */
#define DOT      "\xE2\x80\xA2"
#define DOTS_4   DOT DOT DOT DOT
#define DOTS_16  DOTS_4 DOTS_4 DOTS_4 DOTS_4
#define DOTS_128 DOTS_16 DOTS_16 DOTS_16 DOTS_16 DOTS_16 DOTS_16 DOTS_16 DOTS_16
static const char DOTS[] = DOTS_128;
_Static_assert(sizeof(DOTS) > UI_KEYBOARD_MAX_LENGTH * (sizeof(DOT) - 1), "Too few dots");

static ui_keyboard_t s_keyboard;
static char s_text[UI_KEYBOARD_MAX_LENGTH + 1];
static bool s_visible;          /* False while dots are shown */

static page_t s_page;           /* PAGE_LOWER also stands for PAGE_UPPER, which s_shift decides */
static shift_t s_shift;
static uint32_t s_shift_time;
static int s_pressed;
static bool s_repeated;         /* Delete already worked while it was held */

/* Valid only while the screen is open */
static lv_obj_t * s_keys[KEY_COUNT];
static char s_key_text[CHARACTER_KEYS][2];
static lv_obj_t * s_preview, * s_field, * s_label, * s_cursor, * s_show_button;

/* volatile, or the compiler may leave out writes to memory that is not read again */
static void wipe(char * text, size_t size)
{
    volatile char * p = text;
    while(size--) *p++ = 0;
}

/* ---- The typed text ---- */
static void show_text(void)
{
    const size_t length = strlen(s_text);
    /* Static, so that LVGL does not keep copies of a password */
    lv_label_set_text_static(s_label, s_visible ? s_text : &DOTS[sizeof(DOTS) - 1 - length * (sizeof(DOT) - 1)]);
    lv_obj_update_layout(s_label);

    /* Centred while it fits. After that the end stays in view */
    const bool fits = lv_obj_get_width(s_label) + 2 * lv_obj_get_width(s_cursor) <= lv_obj_get_width(s_field);
    lv_obj_align(s_label, fits ? LV_ALIGN_CENTER : LV_ALIGN_RIGHT_MID, fits ? 0 : -lv_obj_get_width(s_cursor), 0);
    lv_obj_align_to(s_cursor, s_label, LV_ALIGN_OUT_RIGHT_MID, 0, 0);

    /* No cursor means that nothing more can be typed */
    if(length < s_keyboard.max_length) lv_obj_clear_flag(s_cursor, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_cursor, LV_OBJ_FLAG_HIDDEN);
}

static void type(char character)
{
    const size_t length = strlen(s_text);
    if(length >= s_keyboard.max_length) return;
    s_text[length] = character;
    s_text[length + 1] = '\0';
    show_text();
}

static void delete_last(void)
{
    const size_t length = strlen(s_text);
    if(length == 0) return;
    s_text[length - 1] = '\0';
    show_text();
}

/* The pictures that slide stay in PSRAM until the next slide, so a password must not be drawn in them. Only the display
 * itself draws with its own draw_ctx. For anything else, this moves the area that may be drawn off the screen.
 * (LV_EVENT_PREPROCESS could skip the drawing, but does not work in the PC build, where the tests run.) */
static void skip_in_pictures(lv_event_t * e)
{
    static const lv_area_t NOWHERE = {-1, -1, -1, -1};
    lv_draw_ctx_t * draw_ctx = lv_event_get_draw_ctx(e);
    if(draw_ctx != lv_disp_get_default()->driver->draw_ctx) draw_ctx->clip_area = &NOWHERE;
}

static void keep_out_of_pictures(lv_obj_t * obj)
{
    lv_obj_add_event_cb(obj, skip_in_pictures, LV_EVENT_DRAW_MAIN_BEGIN, NULL);
}

/* ---- Closing ---- */
static void destroy(void)
{
    wipe(s_text, sizeof(s_text));
    s_keyboard = (ui_keyboard_t){0};
}

static void close(bool confirm)
{
    void (*confirmed)(const char * text) = confirm ? s_keyboard.confirmed : NULL;
    char text[sizeof(s_text)];
    memcpy(text, s_text, sizeof(text));

    /* Before closing, or text that is not a password would be in the picture that slides out */
    wipe(s_text, sizeof(s_text));
    show_text();
    ui_back();

    if(confirmed) confirmed(text);  /* May open another screen, or the keyboard again */
    wipe(text, sizeof(text));
}

static void on_cancel(lv_event_t * e)
{
    LV_UNUSED(e);
    close(false);
}

static bool swipe(lv_dir_t direction)
{
    if(direction != LV_DIR_TOP) return false;
    close(false);
    return true;
}

/* ---- What the keys show ---- */
static void show_keys(void)
{
    const bool letters = s_page == PAGE_LOWER;
    const char * characters = CHARACTERS[letters && s_shift != SHIFT_OFF ? PAGE_UPPER : s_page];
    for(int i = 0; i < CHARACTER_KEYS; i++) {
        if(s_key_text[i][0] == characters[i]) continue;
        s_key_text[i][0] = characters[i];
        lv_label_set_text_static(s_keys[i], s_key_text[i]);
    }
    lv_label_set_text_static(s_keys[KEY_PAGE], letters ? "123" : "ABC");

    lv_obj_t * shift = s_keys[KEY_SHIFT];
    lv_label_set_text_static(shift, letters ? "" : s_page == PAGE_DIGITS ? "#+=" : "123");
    lv_obj_set_style_bg_img_src(shift, letters ? &ui_img_shift : NULL, 0);
    lv_obj_set_style_bg_img_recolor(shift, s_shift == SHIFT_OFF ? ui_colors.accent : ui_colors.text, 0);
    lv_obj_set_style_bg_color(shift, letters && s_shift == SHIFT_LOCKED ? ui_colors.accent : ui_colors.key, 0);
}

static void press_shift(void)
{
    if(s_page != PAGE_LOWER) {
        s_page = s_page == PAGE_DIGITS ? PAGE_SYMBOLS : PAGE_DIGITS;
    }
    else if(s_shift == SHIFT_ONCE && lv_tick_elaps(s_shift_time) < DOUBLE_TAP_MS) {
        s_shift = SHIFT_LOCKED;
    }
    else {
        s_shift = s_shift == SHIFT_OFF ? SHIFT_ONCE : SHIFT_OFF;
        s_shift_time = lv_tick_get();
    }
    show_keys();
}

/* The keyboard may be closed when this returns */
static void press_key(int key)
{
    switch(key) {
        case KEY_SHIFT:
            press_shift();
            break;
        case KEY_DELETE:
            delete_last();
            break;
        case KEY_PAGE:
            s_page = s_page == PAGE_LOWER ? PAGE_DIGITS : PAGE_LOWER;
            show_keys();
            break;
        case KEY_SPACE:
            type(' ');
            break;
        case KEY_RETURN:
            close(true);
            break;
        default:
            type(s_key_text[key][0]);
            if(s_page == PAGE_LOWER && s_shift == SHIFT_ONCE) {
                s_shift = SHIFT_OFF;
                show_keys();
            }
            break;
    }
}

/* ---- Touch ---- */
/* How far a point is outside a key */
static lv_point_t distance(int key, const lv_point_t * point)
{
    lv_area_t area;
    lv_obj_get_coords(s_keys[key], &area);
    return (lv_point_t){
        .x = LV_MAX3(area.x1 - point->x, 0, point->x - area.x2),
        .y = LV_MAX3(area.y1 - point->y, 0, point->y - area.y2),
    };
}

/* The nearest row, and then the nearest key in it. So a touch at the round edge beside a row still means that row */
static int nearest_key(const lv_point_t * point)
{
    if(s_pressed != NO_KEY) {
        const lv_point_t moved = distance(s_pressed, point);
        if(moved.x <= STICKY_PX && moved.y <= STICKY_PX) return s_pressed;
    }
    int nearest = NO_KEY;
    lv_point_t shortest = {.x = LV_COORD_MAX, .y = REACH_PX};
    for(int i = 0; i < KEY_COUNT; i++) {
        const lv_point_t to_key = distance(i, point);
        if(to_key.y < shortest.y || (to_key.y == shortest.y && to_key.x < shortest.x)) {
            shortest = to_key;
            nearest = i;
        }
    }
    return nearest;
}

/* Darkens the key, and shows its character above the finger that covers it */
static void highlight(int key)
{
    if(key == s_pressed) return;
    if(s_pressed != NO_KEY) lv_obj_clear_state(s_keys[s_pressed], LV_STATE_PRESSED);
    s_pressed = key;
    if(key != NO_KEY) lv_obj_add_state(s_keys[key], LV_STATE_PRESSED);

    if(key == NO_KEY || key >= CHARACTER_KEYS) {
        lv_obj_add_flag(s_preview, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    const lv_coord_t x = lv_obj_get_x(s_keys[key]) + (lv_obj_get_width(s_keys[key]) - PREVIEW_WIDTH) / 2;
    lv_obj_set_pos(s_preview, LV_CLAMP(PREVIEW_MIN_X, x, LV_HOR_RES - PREVIEW_MIN_X - PREVIEW_WIDTH),
                   lv_obj_get_y(s_keys[key]) - PREVIEW_HEIGHT - 4);
    lv_label_set_text_static(s_preview, s_key_text[key]);
    lv_obj_clear_flag(s_preview, LV_OBJ_FLAG_HIDDEN);
}

static void on_touch(lv_event_t * e)
{
    lv_point_t point;
    lv_indev_get_point(lv_indev_get_act(), &point);

    switch(lv_event_get_code(e)) {
        case LV_EVENT_PRESSED:
            s_repeated = false;
            highlight(nearest_key(&point));
            break;
        case LV_EVENT_PRESSING:
            highlight(nearest_key(&point));
            break;
        case LV_EVENT_LONG_PRESSED:
        case LV_EVENT_LONG_PRESSED_REPEAT:
            if(s_pressed == KEY_DELETE) {
                delete_last();
                s_repeated = true;
            }
            break;
        case LV_EVENT_RELEASED: {
            const int key = s_pressed;
            highlight(NO_KEY);
            if(key != NO_KEY && !(key == KEY_DELETE && s_repeated)) press_key(key);
            break;
        }
        case LV_EVENT_PRESS_LOST:
            highlight(NO_KEY);
            break;
        default:
            break;
    }
}

/* ---- Creating ---- */
static lv_obj_t * add_key(lv_obj_t * screen, lv_coord_t x, lv_coord_t y, lv_coord_t width)
{
    lv_obj_t * key = lv_label_create(screen);
    lv_obj_add_style(key, &ui_style_text_key, 0);
    lv_obj_set_style_radius(key, 11, 0);
    lv_obj_set_style_bg_opa(key, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(key, ui_colors.key, 0);
    lv_obj_set_style_bg_color(key, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_set_style_text_align(key, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(key, (KEY_HEIGHT - ui_font_mogra_20.line_height) / 2, 0);
    lv_label_set_text_static(key, "");
    lv_obj_set_pos(key, x, y);
    lv_obj_set_size(key, width, KEY_HEIGHT);
    return key;
}

static void add_icon(lv_obj_t * key, const lv_img_dsc_t * icon)
{
    lv_obj_set_style_bg_img_src(key, icon, 0);
    lv_obj_set_style_bg_img_recolor(key, ui_colors.text, 0);
    lv_obj_set_style_bg_img_recolor_opa(key, LV_OPA_COVER, 0);
}

static void add_keys(lv_obj_t * screen)
{
    /* Figma 58698:370, 58698:381, 58698:393. x, pitch and width are in hundredths of a pixel */
    static const struct { int8_t count; int16_t x, pitch, width, y; } ROWS[] = {
        {10, 1988, 3161, 2486, 107}, {9, 4389, 2979, 2304, 166}, {7, 9226, 2448, 1773, 225},
    };
    int key = 0;
    for(size_t row = 0; row < sizeof(ROWS) / sizeof(ROWS[0]); row++) {
        for(int i = 0; i < ROWS[row].count; i++, key++) {
            const int x = (ROWS[row].x + i * ROWS[row].pitch + 50) / 100;
            s_keys[key] = add_key(screen, (lv_coord_t)x, ROWS[row].y, (lv_coord_t)((ROWS[row].width + 50) / 100));
            s_key_text[key][0] = '\0';  /* show_keys() fills it in */
        }
    }

    /* Figma 58698:440, 58698:444, 58698:404, 58698:405, 58698:448 */
    s_keys[KEY_SHIFT] = add_key(screen, 20, 225, 57);
    s_keys[KEY_DELETE] = add_key(screen, 272, 225, 58);
    s_keys[KEY_PAGE] = add_key(screen, 74, 284, 91);
    s_keys[KEY_SPACE] = add_key(screen, 172, 284, 23);
    s_keys[KEY_RETURN] = add_key(screen, 201, 284, 92);
    add_icon(s_keys[KEY_SHIFT], &ui_img_shift);
    add_icon(s_keys[KEY_DELETE], &ui_img_delete);
    add_icon(s_keys[KEY_RETURN], &ui_img_return);

#ifdef UI_SIM
    static const char * const NAMES[KEY_COUNT] = {
        "Key Q", "Key W", "Key E", "Key R", "Key T", "Key Y", "Key U", "Key I", "Key O", "Key P",
        "Key A", "Key S", "Key D", "Key F", "Key G", "Key H", "Key J", "Key K", "Key L",
        "Key Z", "Key X", "Key C", "Key V", "Key B", "Key N", "Key M",
        "Key Shift", "Key Delete", "Key 123", "Key Space", "Key Return",
    };
    for(int i = 0; i < KEY_COUNT; i++) UI_NAME(s_keys[i], NAMES[i]);
#endif
}

static lv_obj_t * add_button(lv_obj_t * screen, const lv_img_dsc_t * icon, lv_coord_t x, lv_event_cb_t clicked)
{
    lv_obj_t * button = lv_img_create(screen);
    lv_img_set_src(button, icon);
    lv_obj_set_style_img_recolor(button, ui_colors.accent, 0);
    lv_obj_set_style_img_recolor_opa(button, LV_OPA_COVER, 0);
    lv_obj_set_pos(button, x, 30);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(button, 12);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);
    return button;
}

static void on_show(lv_event_t * e)
{
    LV_UNUSED(e);
    s_visible = !s_visible;
    lv_img_set_src(s_show_button, s_visible ? &ui_img_hide : &ui_img_show);
    show_text();
}

/* Not in Figma. Up to two lines between the buttons, the last one always at the same height */
static void add_prompt(lv_obj_t * screen, const char * prompt)
{
    const lv_coord_t width = 148, line_height = ui_font_mogra_14.line_height;
    lv_point_t size;
    lv_txt_get_size(&size, prompt, &ui_font_mogra_14, 0, 0, width, LV_TEXT_FLAG_NONE);

    lv_obj_t * label = lv_label_create(screen);
    lv_obj_add_style(label, &ui_style_text_label, 0);
    lv_obj_set_style_text_font(label, &ui_font_mogra_14, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_size(label, width, LV_MIN(size.y, 2 * line_height));
    lv_label_set_text(label, prompt);
    lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, 50 - LV_VER_RES);
}

static void add_field(lv_obj_t * screen)
{
    s_field = lv_obj_create(screen);
    lv_obj_remove_style_all(s_field);
    lv_obj_clear_flag(s_field, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(s_field, 48, 54);
    lv_obj_set_size(s_field, 264, 25);

    s_label = lv_label_create(s_field);
    lv_obj_add_style(s_label, &ui_style_text_key, 0);

    s_cursor = lv_obj_create(s_field);
    lv_obj_remove_style_all(s_cursor);
    lv_obj_set_style_bg_color(s_cursor, ui_colors.text_blue, 0);
    lv_obj_set_style_bg_opa(s_cursor, LV_OPA_COVER, 0);
    lv_obj_set_size(s_cursor, 2, 20);
}

static void create(lv_obj_t * screen)
{
    if(s_keyboard.max_length == 0 || s_keyboard.max_length > UI_KEYBOARD_MAX_LENGTH) {
        s_keyboard.max_length = UI_KEYBOARD_MAX_LENGTH;
    }
    s_text[0] = '\0';
    if(s_keyboard.text) lv_snprintf(s_text, s_keyboard.max_length + 1U, "%s", s_keyboard.text);
    s_visible = !s_keyboard.password;
    s_page = PAGE_LOWER;
    s_shift = s_keyboard.password || s_text[0] ? SHIFT_OFF : SHIFT_ONCE;  /* Sentences start with a capital */
    s_shift_time = lv_tick_get() - DOUBLE_TAP_MS;
    s_pressed = NO_KEY;

    UI_NAME(screen, "Background");

    /* Figma 58698:453. The bottom corners are outside the round screen */
    lv_obj_t * keyboard = lv_obj_create(screen);
    lv_obj_remove_style_all(keyboard);
    lv_obj_set_style_bg_color(keyboard, ui_colors.keyboard, 0);
    lv_obj_set_style_bg_opa(keyboard, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(keyboard, 27, 0);
    lv_obj_set_pos(keyboard, 0, 80);
    lv_obj_set_size(keyboard, 353, 254);
    UI_NAME(keyboard, "Keyboard");

    add_keys(screen);

    /* Figma 36:921 */
    lv_obj_t * cancel = add_button(screen, &ui_img_cancel, 74, on_cancel);
    UI_NAME(cancel, "CancelButton");
    LV_UNUSED(cancel);

    if(s_keyboard.password) s_show_button = add_button(screen, &ui_img_show, 259, on_show);
    if(s_keyboard.prompt) add_prompt(screen, s_keyboard.prompt);
    add_field(screen);

    lv_obj_t * pad = lv_obj_create(screen);
    lv_obj_remove_style_all(pad);
    lv_obj_clear_flag(pad, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE);  /* Sliding over keys is no swipe */
    lv_obj_set_pos(pad, 0, PAD_TOP);
    lv_obj_set_size(pad, LV_HOR_RES, LV_VER_RES - PAD_TOP);
    lv_obj_add_event_cb(pad, on_touch, LV_EVENT_ALL, NULL);

    s_preview = lv_label_create(screen);
    lv_obj_add_style(s_preview, &ui_style_text_title, 0);
    lv_obj_add_style(s_preview, &ui_style_text_black, 0);
    lv_obj_set_style_text_align(s_preview, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_pad_top(s_preview, (PREVIEW_HEIGHT - ui_font_mogra_28.line_height) / 2, 0);
    lv_obj_set_style_bg_color(s_preview, ui_colors.accent, 0);
    lv_obj_set_style_bg_opa(s_preview, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_preview, 11, 0);
    lv_obj_set_size(s_preview, PREVIEW_WIDTH, PREVIEW_HEIGHT);
    lv_obj_add_flag(s_preview, LV_OBJ_FLAG_HIDDEN);

    if(s_keyboard.password) {
        keep_out_of_pictures(s_label);
        keep_out_of_pictures(s_preview);
    }

    show_keys();
    show_text();
}

void ui_KeyboardScreen_open(const ui_keyboard_t * keyboard)
{
    if(ui_is_open(&ui_KeyboardScreen)) return;
    s_keyboard = *keyboard;
    ui_open(&ui_KeyboardScreen);
    /* Only create() needs these, so the caller may free them now */
    s_keyboard.prompt = NULL;
    s_keyboard.text = NULL;
}

const ui_screen_t ui_KeyboardScreen = {
    .name = "KeyboardScreen",
    .create = create,
    .destroy = destroy,
    .swipe = swipe,
    .overlay = true,
};
