/**
 * @file ui_CoverFlowScreen.c
 * Positions along the row are counted in albums, in steps of 1/256: position 0 has the first album in the middle.
 *
 * The covers are not scaled while they move, which would cost too much: the one nearest to the middle is large and the
 * others are small, each with a picture of its own size.
 */
#include "../ui.h"
#include "../components/ui_Cover.h"

#include <string.h>

#define UNIT        256

#define SLOTS       UI_ALBUM_COVER_SLOTS  /* Covers that exist: those on screen and one more on each side */
#define SMALL       88
#define LARGE       105
#define SMALL_Y     136
#define LARGE_Y     127

#define FLOW_Y      80     /* A drag of the covers can start from here */
#define FLOW_HEIGHT 160
#define SPACING     64     /* px the finger moves from one album to the next */

#define TAP_PX      10     /* A finger that moves less than this taps */
#define COAST_MS    250    /* After letting go, the covers go as far as they would in this time at the same speed */
#define MAX_SPEED   (20 * UNIT)  /* Per second */
#define MIN_TIME_MS 150
#define MAX_TIME_MS 600

/* The bar, from Figma */
#define BAR_X       36
#define BAR_Y       252
#define BAR_WIDTH   288
#define BAR_START   20     /* The filled part at the first album. It reaches the end at the last */
#define BAR_TRAVEL  (BAR_WIDTH - BAR_START)
#define BAR_GAP     5
#define KNOB        9
#define KNOB_END    15     /* From the middle of the knob to the end of the filled part, about */

static uint32_t s_last_id;  /* The album in the middle. Kept while the screen is closed, to come back to it */

/* Valid only while the screen is open */
static int s_count;
static bool s_scanning;
static int32_t s_position;
static int32_t s_target;       /* Where it is moving to by itself */
static lv_obj_t * s_flow, * s_covers[SLOTS], * s_bar, * s_album, * s_song;
static int8_t s_order[SLOTS];  /* The slots, the lowest first */
static char s_album_text[128], s_song_text[128];  /* What the labels were given */

/* The current touch */
static lv_point_t s_start;
static int32_t s_start_position;
static bool s_dragging;
static int32_t s_speed;        /* In positions per second */
static uint32_t s_moved_time;

/* ---- Positions ---- */
static int32_t end_position(void)
{
    return s_count > 1 ? (s_count - 1) * UNIT : 0;
}

static int nearest(int32_t position)
{
    return (int)((position + UNIT / 2) / UNIT);  /* Positions are never negative */
}

/* Twice the x of the middle of a cover, this far from the middle of the row */
static int32_t center_at(int32_t distance)
{
    static const int16_t CENTERS[] = {-106, 108, 228, 355, 484, 601, 814};  /* At -3 to 3. As in Figma, outside the screen at the ends */
    const int32_t from_left = LV_CLAMP(0, distance + 3 * UNIT, 6 * UNIT);
    const int i = (int)LV_MIN(from_left / UNIT, 5);
    return CENTERS[i] + (CENTERS[i + 1] - CENTERS[i]) * (from_left - i * UNIT) / UNIT;
}

/* ---- Showing ---- */
static void set_text(lv_obj_t * label, char * shown, const char * text)
{
    char copy[sizeof(s_album_text)];
    lv_snprintf(copy, sizeof(copy), "%s", text);
    if(strcmp(copy, shown) == 0) return;  /* Or it would be drawn again, such as every second while a song plays */
    lv_snprintf(shown, sizeof(copy), "%s", copy);
    lv_label_set_text(label, copy);
}

static void show_titles(void)
{
    const int album = nearest(s_position);
    if(s_count == 0) {
        set_text(s_album, s_album_text, s_scanning ? "Looking for music..." : "No albums");
        set_text(s_song, s_song_text, "");
        return;
    }
    set_text(s_album, s_album_text, ui_event_album_name(album));
    set_text(s_song, s_song_text, ui_event_album_song(album));
}

/* The pictures for one cover. LARGE is also asked for beside the middle, so that it is there when that one gets there */
static void show_cover(int slot, int album, int middle)
{
    lv_obj_t * cover = s_covers[slot];
    if(album < 0 || album >= s_count) {
        lv_obj_add_flag(cover, LV_OBJ_FLAG_HIDDEN);
        ui_Cover_set(cover, NULL, SMALL);
        ui_event_album_cover(-1, slot, SMALL);
        ui_event_album_cover(-1, slot, LARGE);
        return;
    }
    lv_obj_clear_flag(cover, LV_OBJ_FLAG_HIDDEN);
    const bool near = LV_ABS(album - middle) <= 1;
    const uint16_t * small = ui_event_album_cover(album, slot, SMALL);
    const uint16_t * large = near ? ui_event_album_cover(album, slot, LARGE) : NULL;
    const bool big = album == middle && (large != NULL || small == NULL);
    const lv_coord_t size = big ? LARGE : SMALL;
    const int32_t center = center_at(album * UNIT - s_position);
    lv_obj_set_size(cover, size, size);
    lv_obj_set_pos(cover, (lv_coord_t)((center - size) / 2), (lv_coord_t)((big ? LARGE_Y : SMALL_Y) - FLOW_Y));
    ui_Cover_set(cover, big ? large : small, size);
    if(!near) ui_event_album_cover(-1, slot, LARGE);  /* After the cover no longer draws it */
}

static void show(int32_t position)
{
    s_position = position;
    const int middle = nearest(position);

    /* The farthest first: the cover that is asked for last is loaded first, and lies on top */
    const int first = (int)(position / UNIT) - (SLOTS / 2 - 1);
    int albums[SLOTS];
    int8_t order[SLOTS];
    for(int i = 0; i < SLOTS; i++) {
        const int album = first + i;
        const int slot = (album % SLOTS + SLOTS) % SLOTS;
        albums[slot] = album;
        int at = i;
        while(at > 0 && LV_ABS(albums[order[at - 1]] * UNIT - position) < LV_ABS(album * UNIT - position)) {
            order[at] = order[at - 1];
            at--;
        }
        order[at] = (int8_t)slot;
    }
    for(int i = 0; i < SLOTS; i++) show_cover(order[i], albums[order[i]], middle);
    if(memcmp(order, s_order, sizeof(order)) != 0) {
        memcpy(s_order, order, sizeof(order));
        for(int i = 0; i < SLOTS; i++) lv_obj_move_foreground(s_covers[order[i]]);
    }

    if(s_count > 0) {
        s_last_id = ui_event_album_id(middle);
        lv_obj_clear_flag(s_bar, LV_OBJ_FLAG_HIDDEN);
    }
    else {
        lv_obj_add_flag(s_bar, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_invalidate(s_bar);
    show_titles();
}

/* ---- Moving by itself ---- */
static void on_move(void * var, int32_t position)
{
    LV_UNUSED(var);
    show(position);
}

static void stop(void)
{
    lv_anim_del(&s_position, on_move);
}

static void move_to(int album, uint32_t time)
{
    stop();
    s_target = LV_CLAMP(0, album * UNIT, end_position());
    if(s_target == s_position) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &s_position);
    lv_anim_set_exec_cb(&a, on_move);
    lv_anim_set_values(&a, s_position, s_target);
    lv_anim_set_time(&a, time);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

/* ---- Touching the covers ---- */
static void grab(const lv_point_t * point)
{
    s_dragging = true;
    s_start = *point;
    s_start_position = s_position;
    s_speed = 0;
    s_moved_time = lv_tick_get();
}

static void drag(const lv_point_t * point)
{
    if(!s_dragging) {
        if(LV_ABS(point->x - s_start.x) >= TAP_PX || LV_ABS(point->y - s_start.y) >= TAP_PX) grab(point);
        return;
    }
    const uint32_t elapsed = lv_tick_elaps(s_moved_time);
    if(elapsed == 0) return;
    const int32_t position = LV_CLAMP(0, s_start_position - (point->x - s_start.x) * UNIT / SPACING, end_position());
    const int32_t speed = LV_CLAMP(-MAX_SPEED, (position - s_position) * 1000 / (int32_t)elapsed, MAX_SPEED);
    s_speed = (s_speed + speed) / 2;  /* Evens out the steps of the touch panel. Holding still brings it to 0 */
    s_moved_time = lv_tick_get();
    if(position != s_position) show(position);
}

static void let_go(int32_t speed)
{
    const int album = nearest(LV_CLAMP(0, s_position + speed * COAST_MS / 1000, end_position()));
    /* The animation starts 2.64 times as fast as its average */
    const int32_t time = speed == 0 ? 0 : LV_ABS(album * UNIT - s_position) * 2640 / LV_ABS(speed);
    move_to(album, (uint32_t)LV_CLAMP(MIN_TIME_MS, time, MAX_TIME_MS));
}

static void on_flow(lv_event_t * e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if(code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    lv_point_t point;
    lv_indev_get_point(lv_indev_get_act(), &point);
    if(code == LV_EVENT_PRESSED) {
        stop();
        s_dragging = false;
        s_start = point;
        if(s_position % UNIT != 0) grab(&point);  /* Touching covers that move stops them, and is no tap */
    }
    else if(code == LV_EVENT_PRESSING) {
        drag(&point);
    }
    else if(s_dragging) {
        s_dragging = false;
        let_go(code == LV_EVENT_RELEASED ? s_speed : 0);
    }
    else if(code == LV_EVENT_RELEASED && s_count > 0) {
        const lv_area_t middle = {(LV_HOR_RES - LARGE) / 2 - 2, LARGE_Y, (LV_HOR_RES + LARGE) / 2 - 3, LARGE_Y + LARGE - 1};
        if(_lv_area_is_point_on(&middle, &point, 0)) ui_event_album_play(nearest(s_position));
    }
}

/* ---- The bar ---- */
static void draw_part(lv_draw_ctx_t * ctx, const lv_area_t * bar, lv_color_t color, int x, int y, int width, int height)
{
    if(width <= 0) return;
    const lv_area_t area = {
        .x1 = (lv_coord_t)(bar->x1 + x), .y1 = (lv_coord_t)(bar->y1 + y),
        .x2 = (lv_coord_t)(bar->x1 + x + width - 1), .y2 = (lv_coord_t)(bar->y1 + y + height - 1),
    };
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = color;
    rect.radius = LV_RADIUS_CIRCLE;
    lv_draw_rect(ctx, &rect, &area);
}

static void draw_bar(lv_draw_ctx_t * ctx, const lv_area_t * bar)
{
    const int32_t end = end_position();
    const int filled = BAR_START + (end > 0 ? (int)((int64_t)BAR_TRAVEL * s_position / end) : 0);
    draw_part(ctx, bar, ui_colors.accent, 0, 2, filled, KNOB);
    draw_part(ctx, bar, ui_colors.track, filled + BAR_GAP, 2, BAR_WIDTH - filled - BAR_GAP, KNOB);
    if(filled + BAR_GAP <= BAR_WIDTH - 7) draw_part(ctx, bar, ui_colors.accent, BAR_WIDTH - 7, 5, 4, 4);
    draw_part(ctx, bar, lv_color_mix(ui_colors.text_blue, ui_colors.accent, LV_OPA_40), filled - KNOB_END - KNOB / 2, 2,
              KNOB, KNOB);
}

static void on_bar(lv_event_t * e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    lv_area_t bar;
    lv_obj_get_coords(lv_event_get_target(e), &bar);
    if(code == LV_EVENT_DRAW_MAIN) {
        draw_bar(lv_event_get_draw_ctx(e), &bar);
        return;
    }
    if(code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        lv_point_t point;
        lv_indev_get_point(lv_indev_get_act(), &point);
        stop();
        const int travel = LV_CLAMP(0, point.x - bar.x1 - (BAR_START - KNOB_END), BAR_TRAVEL);  /* The knob follows the finger */
        const int32_t position = (int32_t)((int64_t)travel * end_position() / BAR_TRAVEL);
        if(position != s_position) show(position);
    }
    else if(code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        move_to(nearest(s_position), MIN_TIME_MS);
    }
}

/* ---- Albums ---- */
/* The place of the album with this number, or -1 */
static int find(uint32_t id)
{
    for(int i = 0; i < s_count; i++) {
        if(ui_event_album_id(i) == id) return i;
    }
    return -1;
}

/* The album to start with: the one that plays, else the one from last time */
static int first_album(void)
{
    int album = ui_event_album_playing();
    if(album < 0) album = find(s_last_id);
    return album < 0 ? 0 : album;
}

void ui_CoverFlowScreen_update_albums(bool scanning)
{
    if(!ui_is_open(&ui_CoverFlowScreen)) return;
    s_scanning = scanning;

    const int before = s_count;
    const int middle = nearest(s_position);
    const bool moving = lv_anim_get(&s_position, on_move) != NULL;
    s_count = ui_event_albums();

    /* The same album stays in the middle, or where the finger or the animation had it */
    int album = before > 0 ? find(s_last_id) : first_album();
    if(album < 0) album = LV_MIN(middle, LV_MAX(s_count - 1, 0));
    const int32_t shift = before > 0 ? (album - middle) * UNIT : album * UNIT - s_position;
    s_start_position += shift;
    show(LV_CLAMP(0, s_position + shift, end_position()));
    if(moving) move_to((int)((s_target + shift) / UNIT), MIN_TIME_MS);
}

void ui_CoverFlowScreen_update_covers(void)
{
    if(ui_is_open(&ui_CoverFlowScreen)) show(s_position);
}

void ui_CoverFlowScreen_update_song(void)
{
    if(ui_is_open(&ui_CoverFlowScreen)) show_titles();
}

/* ---- The screen ---- */
static lv_obj_t * add_box(lv_obj_t * parent, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, width, height);
    return box;
}

/* One line of text, which may be wider than its Figma layer, around the layer's middle. Longer ones end in dots */
static lv_obj_t * add_title(lv_obj_t * box, lv_style_t * style, const lv_font_t * font)
{
    lv_obj_add_flag(box, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_t * label = lv_label_create(box);
    lv_obj_add_style(label, style, 0);
    if(font) lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_size(label, 240, lv_font_get_line_height(lv_obj_get_style_text_font(label, 0)));
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 0);
    lv_label_set_text(label, "");
    return label;
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_count = 0;
    s_scanning = false;
    s_position = 0;
    s_dragging = false;
    s_album_text[0] = s_song_text[0] = '\0';

    s_flow = add_box(screen, 0, FLOW_Y, LV_HOR_RES, FLOW_HEIGHT);
    lv_obj_add_flag(s_flow, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_flow, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(s_flow, on_flow, LV_EVENT_ALL, NULL);
    for(int i = 0; i < SLOTS; i++) s_covers[i] = ui_Cover_create(s_flow, SMALL);
    memset(s_order, -1, sizeof(s_order));

    /* Figma 122:208 */
    lv_obj_t * mascot = lv_img_create(screen);
    lv_img_set_src(mascot, &ui_img_mascot_star);
    lv_obj_set_pos(mascot, 242, 262);
    UI_NAME(mascot, "Mascot");

    /* Figma 113:327 */
    lv_obj_t * title = ui_CurvedTitle_create(screen, &(ui_curved_title_t){
        .text = "Cover flow", .style = &ui_style_text_body, .size = 22.5f,
        .x = 97.875f, .y = 22.5f, .width = 174.375f, .height = 69.75f,
    });
    UI_NAME(title, "ScreenTitle");
    LV_UNUSED(title);

    /* Figma 113:337 */
    s_bar = add_box(screen, BAR_X, BAR_Y, BAR_WIDTH, 19);
    lv_obj_add_flag(s_bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(s_bar, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_set_ext_click_area(s_bar, 14);
    lv_obj_add_event_cb(s_bar, on_bar, LV_EVENT_ALL, NULL);
    UI_NAME(s_bar, "ProgressBar");

    /* Figma 116:379, 116:378 */
    lv_obj_t * song = add_box(screen, 147, 85, 60, 21);
    lv_obj_t * album = add_box(screen, 90, 100, 173, 19);
    s_song = add_title(song, &ui_style_text_small, NULL);
    s_album = add_title(album, &ui_style_text_black, &ui_font_mogra_15);
    UI_NAME(song, "SongTitle");
    UI_NAME(album, "AlbumTitle");

    /* Figma 58699:245, 122:210 */
    lv_obj_t * bubble = lv_img_create(screen);
    lv_img_set_src(bubble, &ui_img_speech_bubble_wide);
    lv_obj_set_pos(bubble, 146, 281);
    UI_NAME(bubble, "SpeechBubble");
    /* A space fewer than in Figma, as LVGL makes them wider */
    lv_obj_t * speech = ui_add_text(screen, &ui_style_text_black, "      It\xE2\x80\x99s\nbeautiful", 160, 302, 73, 25);
    lv_obj_set_style_text_font(speech, &ui_font_mogra_14, 0);
    UI_NAME(lv_obj_get_parent(speech), "SpeechText");

    s_count = ui_event_albums();
    show(first_album() * UNIT);

#ifdef UI_SIM
    /* The names of the covers in Figma, as they are when the screen opens */
    static const char * const NAMES[] = {"Cover1", "Cover2", "CoverSelected", "Cover4", "Cover5"};
    for(int i = 0; i < 5; i++) {
        const int at = nearest(s_position) - 2 + i;
        if(at >= 0 && at < s_count) UI_NAME(s_covers[at % SLOTS], NAMES[i]);
    }
#endif
}

static void destroy(void)
{
    stop();
    ui_event_albums_closed();
}

const ui_screen_t ui_CoverFlowScreen = {
    .name = "CoverFlowScreen",
    .create = create,
    .destroy = destroy,
};
