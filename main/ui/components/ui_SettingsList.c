/* Figma: SettingsRow 58716:282, whose description has the sizes and says how rows move at the round edge, and
 * TimezoneRow 58735:482 */
#include "ui_SettingsList.h"

#include <string.h>

#include "../ui.h"

#define LIST_TOP     56   /* Whole rows are between these two */
#define LIST_BOTTOM  304
#define ROW_X        44
#define ROW_WIDTH    272
#define ROW_HEIGHT   56
#define ROW_GAP      8
#define ROW_PAD      20
#define MOST_SHIFT   64   /* How far a row moves to the right when it leaves that space */

#define BIN_X        224  /* A round button at the end of a row */
#define BIN_Y        8
#define BIN_SIZE     40

#define SLIDER_WIDTH    (ROW_WIDTH - 2 * ROW_PAD)
#define SLIDER_HEIGHT   44
#define BAR_HEIGHT      26
#define HANDLE_WIDTH    5
#define HANDLE_GAP      4  /* Between the handle and the bars beside it */

/* ---- Placing the rows ----
 * The first two children of the list are the title and the mascot. The others are the rows. */
enum { CHILD_TITLE, CHILD_MASCOT, FIRST_ROW };

static bool is_visible(const lv_obj_t * row)
{
    return !lv_obj_has_flag(row, LV_OBJ_FLAG_HIDDEN);
}

static void shift_rows(const lv_obj_t * list)
{
    const lv_coord_t scrolled = lv_obj_get_scroll_y(list);
    for(uint32_t i = FIRST_ROW; i < lv_obj_get_child_cnt(list); i++) {
        lv_obj_t * row = lv_obj_get_child(list, (int32_t)i);
        const lv_coord_t top = LIST_TOP + lv_obj_get_style_y(row, 0) - scrolled;
        const lv_coord_t outside = LV_MAX(LIST_TOP - top, top + lv_obj_get_style_height(row, 0) - LIST_BOTTOM);
        const lv_coord_t x = ROW_X + LV_CLAMP(0, outside, MOST_SHIFT);
        if(x != lv_obj_get_style_x(row, 0)) lv_obj_set_x(row, x);
    }
}

static lv_coord_t find_rows_end(const lv_obj_t * list)
{
    lv_coord_t rows_end = 0;
    for(uint32_t i = FIRST_ROW; i < lv_obj_get_child_cnt(list); i++) {
        const lv_obj_t * row = lv_obj_get_child(list, (int32_t)i);
        if(is_visible(row)) rows_end = lv_obj_get_style_y(row, 0) + lv_obj_get_style_height(row, 0);
    }
    return rows_end;
}

/* How far the list can scroll */
static lv_coord_t furthest(const lv_obj_t * list)
{
    return LV_MAX(0, find_rows_end(list) - (LIST_BOTTOM - LIST_TOP));
}

static void place_rows(lv_obj_t * list)
{
    lv_coord_t y = 0;
    for(uint32_t i = FIRST_ROW; i < lv_obj_get_child_cnt(list); i++) {
        lv_obj_t * row = lv_obj_get_child(list, (int32_t)i);
        if(!is_visible(row)) continue;
        lv_obj_set_y(row, y);
        y = (lv_coord_t)(y + lv_obj_get_style_height(row, 0) + ROW_GAP);
    }

    /* The list stops with one of these rows at the top. Below the last one that is needed to reach the end it would stop
     * with empty space at the bottom. */
    const lv_coord_t end = furthest(list);
    lv_coord_t before = -1;
    for(uint32_t i = FIRST_ROW; i < lv_obj_get_child_cnt(list); i++) {
        lv_obj_t * row = lv_obj_get_child(list, (int32_t)i);
        if(before < end) lv_obj_add_flag(row, LV_OBJ_FLAG_SNAPPABLE);
        else lv_obj_clear_flag(row, LV_OBJ_FLAG_SNAPPABLE);
        if(is_visible(row)) before = lv_obj_get_style_y(row, 0);
    }

    lv_obj_set_y(lv_obj_get_child(list, CHILD_MASCOT), LIST_BOTTOM - LIST_TOP + end + 4);
    shift_rows(list);
}

void ui_SettingsList_lift_mascot(lv_obj_t * list)
{
    /* Figma 58788:1056 and 58788:1151 */
    const lv_coord_t rows_end = find_rows_end(list);
    if(rows_end < LIST_BOTTOM - LIST_TOP - 20) lv_obj_set_y(lv_obj_get_child(list, CHILD_MASCOT), rows_end + 20);
}

static void on_scroll(lv_event_t * e)
{
    shift_rows(lv_event_get_target(e));
}

void ui_SettingsList_scroll_to(lv_obj_t * list, lv_coord_t y)
{
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list, LV_CLAMP(0, y, furthest(list)), LV_ANIM_OFF);
}

bool ui_SettingsList_is_calm(lv_obj_t * list)
{
    /* A scroll goes on after the finger left: thrown, or snapping to a row */
    if(lv_obj_is_scrolling(list) || lv_anim_get(list, NULL)) return false;
    return lv_disp_get_inactive_time(NULL) >= 1000;
}

void ui_SettingsList_show(lv_obj_t * list, const lv_obj_t * row)
{
    const lv_coord_t y = lv_obj_get_style_y(row, 0), bottom = y + lv_obj_get_style_height(row, 0);
    const lv_coord_t scrolled = lv_obj_get_scroll_y(list);
    if(y < scrolled) ui_SettingsList_scroll_to(list, y);
    else if(bottom - scrolled > LIST_BOTTOM - LIST_TOP) ui_SettingsList_scroll_to(list, bottom - (LIST_BOTTOM - LIST_TOP));
}

lv_obj_t * ui_SettingsTitle_create(lv_obj_t * parent, const char * title)
{
    /* A wide title gets a smaller font, because the round screen is narrow at the top */
    lv_style_t * const styles[] = { &ui_style_text_title, &ui_style_text_body, &ui_style_text_label };
    const lv_font_t * const fonts[] = { &ui_font_mogra_28, &ui_font_mogra_23, &ui_font_mogra_17 };
    const lv_coord_t room = 170;
    int size = 0;
    while(size < 2 && lv_txt_get_width(title, (uint32_t)strlen(title), fonts[size], 0, LV_TEXT_FLAG_NONE) > room) size++;

    lv_obj_t * label = lv_label_create(parent);
    lv_obj_add_style(label, styles[size], 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_label_set_text(label, title);
    lv_obj_set_size(label, 240, fonts[size]->line_height);
    /* The middle size is at y 24 in TimezoneScreen. The smallest ends where the largest does */
    lv_obj_set_pos(label, 60, (lv_coord_t)(size == 1 ? 24 : 15 + ui_font_mogra_28.line_height - fonts[size]->line_height));
    UI_NAME(label, "Title");
    return label;
}

static lv_obj_t * create_list(lv_obj_t * screen, const char * title, bool with_mascot, bool scrolls)
{
    UI_NAME(screen, "Background");

    lv_obj_t * list = lv_obj_create(screen);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_pad_top(list, LIST_TOP, 0);
    /* Below the mascot, or else below the last row */
    lv_obj_set_style_pad_bottom(list, with_mascot ? 2 : LV_VER_RES - LIST_BOTTOM, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scroll_snap_y(list, LV_SCROLL_SNAP_START);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(list, on_scroll, LV_EVENT_SCROLL, NULL);
    if(scrolls) UI_NAME(list, "List");
    else lv_obj_clear_flag(list, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t * title_label = ui_SettingsTitle_create(list, title);
    lv_obj_set_y(title_label, lv_obj_get_style_y(title_label, 0) - LIST_TOP);
    lv_obj_clear_flag(title_label, LV_OBJ_FLAG_SNAPPABLE);

    /* A list without a mascot has a hidden object in its place, so that the rows are where they are expected */
    lv_obj_t * mascot = with_mascot ? lv_img_create(list) : lv_obj_create(list);
    lv_obj_clear_flag(mascot, LV_OBJ_FLAG_SNAPPABLE);
    if(with_mascot) {
        lv_img_set_src(mascot, &ui_img_mascot_settings);
        lv_obj_set_x(mascot, 158);
        UI_NAME(mascot, "Mascot");
    }
    else {
        lv_obj_remove_style_all(mascot);
        lv_obj_add_flag(mascot, LV_OBJ_FLAG_HIDDEN);
    }

    place_rows(list);
    return list;
}

lv_obj_t * ui_SettingsList_create(lv_obj_t * screen, const char * title)
{
    return create_list(screen, title, true, true);
}

lv_obj_t * ui_SettingsList_create_plain(lv_obj_t * screen, const char * title)
{
    return create_list(screen, title, false, true);
}

lv_obj_t * ui_SettingsList_create_fixed(lv_obj_t * screen, const char * title)
{
    return create_list(screen, title, false, false);
}

/* ---- Rows ---- */
static lv_obj_t * add_row(lv_obj_t * list, lv_coord_t height)
{
    lv_obj_t * row = lv_obj_create(list);
    lv_obj_remove_style_all(row);
    lv_obj_add_style(row, &ui_style_row, 0);
    lv_obj_add_style(row, &ui_style_row_marked, LV_STATE_CHECKED);
    lv_obj_set_size(row, ROW_WIDTH, height);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    return row;
}

lv_obj_t * ui_SettingsList_add_empty(lv_obj_t * list)
{
    lv_obj_t * row = add_row(list, ROW_HEIGHT);
    place_rows(list);
    return row;
}

void ui_SettingsList_remove(lv_obj_t * row)
{
    lv_obj_t * list = lv_obj_get_parent(row);
    lv_obj_del(row);
    place_rows(list);
}

/* The label, and the value if there is one */
static void add_texts(lv_obj_t * row, const char * label, const char * value)
{
    lv_obj_t * label_text = lv_label_create(row);
    lv_obj_add_style(label_text, &ui_style_text_key, 0);
    lv_label_set_long_mode(label_text, LV_LABEL_LONG_DOT);
    lv_label_set_text(label_text, label);
    lv_obj_set_height(label_text, ui_font_mogra_20.line_height);
    if(!value) {
        lv_obj_set_flex_grow(label_text, 1);
        return;
    }

    /* A long value ends in dots, and not the label */
    lv_obj_t * value_text = lv_label_create(row);
    lv_obj_add_style(value_text, &ui_style_text_label, 0);
    lv_obj_set_style_text_align(value_text, LV_TEXT_ALIGN_RIGHT, 0);
    lv_label_set_long_mode(value_text, LV_LABEL_LONG_DOT);
    lv_label_set_text(value_text, value);
    lv_obj_set_height(value_text, ui_font_mogra_17.line_height);
    lv_obj_set_flex_grow(value_text, 1);
}

static lv_obj_t * add_icon(lv_obj_t * row, const lv_img_dsc_t * image, lv_color_t color)
{
    lv_obj_t * icon = lv_img_create(row);
    lv_img_set_src(icon, image);
    lv_obj_set_style_img_recolor(icon, color, 0);
    lv_obj_set_style_img_recolor_opa(icon, LV_OPA_COVER, 0);
    return icon;
}

lv_obj_t * ui_SettingsList_add_open(lv_obj_t * list, const lv_img_dsc_t * icon, const char * label, const char * value,
                                    lv_event_cb_t tapped, void * user_data)
{
    lv_obj_t * row = add_row(list, ROW_HEIGHT);
    lv_obj_add_style(row, &ui_style_row_pressed, LV_STATE_PRESSED);
    if(icon) add_icon(row, icon, ui_colors.icon);
    add_texts(row, label, value);
    add_icon(row, &ui_img_chevron, ui_colors.text_blue);
    lv_obj_add_event_cb(row, tapped, LV_EVENT_CLICKED, user_data);
    place_rows(list);
    return row;
}

lv_obj_t * ui_SettingsList_add_value(lv_obj_t * list, const char * label, const char * value)
{
    lv_obj_t * row = add_row(list, ROW_HEIGHT);
    add_texts(row, label, value);
    place_rows(list);
    return row;
}

lv_obj_t * ui_SettingsList_add_choice(lv_obj_t * list, const char * label, lv_event_cb_t tapped, void * user_data)
{
    lv_obj_t * row = ui_SettingsList_add_value(list, label, NULL);
    lv_obj_add_style(row, &ui_style_row_pressed, LV_STATE_PRESSED);
    lv_obj_add_event_cb(row, tapped, LV_EVENT_CLICKED, user_data);
    return row;
}

/* ---- Switch ---- */
#define SWITCH_WIDTH   56
#define SWITCH_HEIGHT  32
#define SWITCH_BORDER  2  /* While it is off */
#define KNOB_SIZE      24
#define KNOB_IN        4  /* From the sides of the switch */

lv_obj_t * ui_SettingsList_add_switch(lv_obj_t * list, const lv_img_dsc_t * icon, const char * label,
                                      lv_event_cb_t tapped, void * user_data)
{
    lv_obj_t * row = ui_SettingsList_add_choice(list, label, tapped, user_data);
    if(icon) lv_obj_move_to_index(add_icon(row, icon, ui_colors.icon), 0);
    lv_obj_t * track = lv_obj_create(row);
    lv_obj_remove_style_all(track);
    lv_obj_clear_flag(track, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(track, SWITCH_WIDTH, SWITCH_HEIGHT);
    lv_obj_set_style_radius(track, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(track, ui_colors.accent, 0);

    lv_obj_t * knob = lv_obj_create(track);
    lv_obj_remove_style_all(knob);
    lv_obj_clear_flag(knob, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(knob, KNOB_SIZE, KNOB_SIZE);
    lv_obj_set_style_radius(knob, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(knob, LV_OPA_COVER, 0);

    ui_SettingsRow_set_on(row, false);
    return row;
}

void ui_SettingsRow_set_on(lv_obj_t * row, bool on)
{
    lv_obj_t * track = lv_obj_get_child(row, -1);
    lv_obj_t * knob = lv_obj_get_child(track, 0);
    const lv_coord_t border = on ? 0 : SWITCH_BORDER;
    lv_obj_set_style_border_width(track, border, 0);
    lv_obj_set_style_bg_color(track, on ? ui_colors.text_blue : ui_colors.track, 0);
    lv_obj_set_style_bg_color(knob, on ? ui_colors.background : ui_colors.accent, 0);
    /* Positions count from inside the border */
    const lv_coord_t x = on ? SWITCH_WIDTH - KNOB_IN - KNOB_SIZE : KNOB_IN;
    lv_obj_set_pos(knob, (lv_coord_t)(x - border), (lv_coord_t)(KNOB_IN - border));
}

/* ---- Rows that draw themselves ---- */
#define DETAIL_PAD   7   /* Above the name */
#define ICON_GAP     10
#define LINE_BYTES   64  /* The most of a line that is drawn */

typedef struct {
    lv_obj_t obj;
    const ui_details_t * details;
    int number;
} detail_row_t;

/* One line, ending in dots if it does not fit */
static void draw_line(lv_draw_ctx_t * ctx, const char * text, const lv_font_t * font, lv_color_t color,
                      const lv_area_t * area)
{
    const lv_coord_t room = lv_area_get_width(area);
    char cut[LINE_BYTES];
    if(lv_txt_get_width(text, (uint32_t)strlen(text), font, 0, LV_TEXT_FLAG_NONE) > room) {
        const lv_coord_t dots = lv_txt_get_width("...", 3, font, 0, LV_TEXT_FLAG_NONE);
        uint32_t length = 0, next = 0;
        while(text[next]) {
            _lv_txt_encoded_next(text, &next);  /* A letter can have several bytes */
            if(next > sizeof(cut) - 4 || lv_txt_get_width(text, next, font, 0, LV_TEXT_FLAG_NONE) + dots > room) break;
            length = next;
        }
        memcpy(cut, text, length);
        memcpy(cut + length, "...", 4);
        text = cut;
    }

    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.font = font;
    dsc.color = color;
    dsc.flag = LV_TEXT_FLAG_EXPAND;  /* Never a second line */
    lv_draw_label(ctx, &dsc, area, text, NULL);
}

/* In the middle of the row's height, with its left side at x */
static void draw_icon(lv_draw_ctx_t * ctx, const lv_img_dsc_t * image, lv_color_t color, const lv_area_t * row,
                      lv_coord_t x)
{
    lv_draw_img_dsc_t dsc;
    lv_draw_img_dsc_init(&dsc);
    dsc.recolor = color;
    dsc.recolor_opa = LV_OPA_COVER;
    const lv_coord_t y = (lv_coord_t)(row->y1 + (ROW_HEIGHT - image->header.h) / 2);
    const lv_area_t area = { x, y, (lv_coord_t)(x + image->header.w - 1), (lv_coord_t)(y + image->header.h - 1) };
    lv_draw_img(ctx, &dsc, &area, image);
}

static void draw_detail(const detail_row_t * row, lv_draw_ctx_t * ctx)
{
    ui_detail_t detail = { .name = "" };
    row->details->describe(row->number, &detail);
    lv_area_t area;
    lv_obj_get_coords(&row->obj, &area);

    /* The icons from both sides, and the texts in what is left */
    lv_coord_t start = (lv_coord_t)(area.x1 + ROW_PAD);
    if(detail.icon) {
        draw_icon(ctx, detail.icon, detail.icon_color, &area, start);
        start = (lv_coord_t)(start + detail.icon->header.w + ICON_GAP);
    }
    lv_coord_t end = (lv_coord_t)(area.x1 + (detail.bin ? BIN_X - ICON_GAP : ROW_WIDTH - ROW_PAD));
    if(detail.chevron) {
        end = (lv_coord_t)(end - ui_img_chevron.header.w);
        draw_icon(ctx, &ui_img_chevron, ui_colors.text_blue, &area, end);
        end = (lv_coord_t)(end - ICON_GAP);
    }
    if(detail.tick) {
        end = (lv_coord_t)(end - ui_img_tick.header.w);
        draw_icon(ctx, &ui_img_tick, ui_colors.text_blue, &area, end);
        end = (lv_coord_t)(end - ICON_GAP);
    }

    const lv_coord_t above = detail.text[0] ? DETAIL_PAD : (ROW_HEIGHT - ui_font_mogra_20.line_height) / 2;
    lv_area_t line = { start, (lv_coord_t)(area.y1 + above), (lv_coord_t)(end - 1), 0 };
    line.y2 = (lv_coord_t)(line.y1 + ui_font_mogra_20.line_height - 1);
    draw_line(ctx, detail.name, &ui_font_mogra_20, ui_colors.text, &line);
    if(!detail.text[0]) return;
    line.y1 = (lv_coord_t)(line.y2 + 1);
    line.y2 = (lv_coord_t)(line.y1 + ui_font_mogra_15.line_height - 1);
    draw_line(ctx, detail.text, &ui_font_mogra_15, ui_colors.text_blue, &line);
}

static void detail_event(const lv_obj_class_t * type, lv_event_t * e)
{
    if(lv_obj_event_base(type, e) != LV_RES_OK) return;  /* Draws the background */

    detail_row_t * row = (detail_row_t *)lv_event_get_target(e);
    const lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_DRAW_MAIN) draw_detail(row, lv_event_get_draw_ctx(e));
    /* The row may be deleted after each of these */
    else if(code == LV_EVENT_LONG_PRESSED) {
        if(row->details->held) row->details->held(row->number);
    }
    else if(code == LV_EVENT_SHORT_CLICKED) {  /* Not after a long press */
        if(row->details->held) row->details->tapped(row->number);
    }
    else if(code == LV_EVENT_CLICKED) {
        if(!row->details->held) row->details->tapped(row->number);
    }
}

static const lv_obj_class_t detail_row_class = {
    .base_class = &lv_obj_class,
    .event_cb = detail_event,
    .width_def = ROW_WIDTH,
    .height_def = ROW_HEIGHT,
    .instance_size = sizeof(detail_row_t),
};

lv_obj_t * ui_SettingsList_add_details(lv_obj_t * list, int count, const ui_details_t * details)
{
    lv_obj_t * first = NULL;
    for(int i = 0; i < count; i++) {
        lv_obj_t * row = lv_obj_class_create_obj(&detail_row_class, list);
        lv_obj_class_init_obj(row);
        ((detail_row_t *)row)->details = details;
        ((detail_row_t *)row)->number = i;
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_style(row, &ui_style_row, 0);
        lv_obj_add_style(row, &ui_style_row_pressed, LV_STATE_PRESSED);
        if(!first) first = row;
    }
    place_rows(list);  /* Once for all of them, which for many rows is much quicker */
    return first;
}

/* ---- Bin ---- */
lv_obj_t * ui_SettingsRow_add_bin(lv_obj_t * row, lv_event_cb_t forget, void * user_data)
{
    /* Where it is. Shared by all rows, because a style of its own takes each of them about 100 bytes of heap */
    static lv_style_t place;
    static bool made;
    if(!made) {
        made = true;
        lv_style_init(&place);
        lv_style_set_x(&place, BIN_X - ROW_PAD);
        lv_style_set_y(&place, BIN_Y);
        lv_style_set_width(&place, BIN_SIZE);
        lv_style_set_height(&place, BIN_SIZE);
        lv_style_set_bg_img_src(&place, &ui_img_forget);
    }

    lv_obj_t * bin = lv_obj_create(row);
    lv_obj_remove_style_all(bin);
    lv_obj_add_flag(bin, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_clear_flag(bin, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_style(bin, &ui_style_row_button, 0);
    lv_obj_add_style(bin, &ui_style_row_button_pressed, LV_STATE_PRESSED);
    lv_obj_add_style(bin, &place, 0);
    lv_obj_set_ext_click_area(bin, BIN_Y);  /* Which makes it 56 x 56 */
    lv_obj_add_event_cb(bin, forget, LV_EVENT_CLICKED, user_data);
    return bin;
}

/* ---- Slider ---- */
enum { PART_LEVEL, PART_TRACK, PART_HANDLE };

static lv_obj_t * find_slider(const lv_obj_t * row)
{
    return lv_obj_get_child(row, -1);
}

static void on_slide(lv_event_t * e);

static void show_percent(lv_obj_t * slider, int percent)
{
    lv_obj_set_user_data(slider, (void *)(intptr_t)percent);  // NOLINT(performance-no-int-to-ptr): only kept, never followed

    const int handle = LV_CLAMP(0, (percent * SLIDER_WIDTH - 100 * HANDLE_WIDTH / 2) / 100, SLIDER_WIDTH - HANDLE_WIDTH);
    const int track = handle + HANDLE_WIDTH + HANDLE_GAP;
    lv_obj_set_width(lv_obj_get_child(slider, PART_LEVEL), (lv_coord_t)LV_MAX(0, handle - HANDLE_GAP));
    lv_obj_set_x(lv_obj_get_child(slider, PART_TRACK), (lv_coord_t)track);
    lv_obj_set_width(lv_obj_get_child(slider, PART_TRACK), (lv_coord_t)LV_MAX(0, SLIDER_WIDTH - track));
    lv_obj_set_x(lv_obj_get_child(slider, PART_HANDLE), (lv_coord_t)handle);

    char text[16];
    const ui_slider_t * type = lv_obj_get_event_user_data(slider, on_slide);
    if(type->describe) type->describe(percent, text, sizeof(text));
    else lv_snprintf(text, sizeof(text), "%d%%", percent);
    ui_SettingsRow_set_value(lv_obj_get_parent(slider), text);
}

static int shown_percent(const lv_obj_t * slider)
{
    return (int)(intptr_t)lv_obj_get_user_data((lv_obj_t *)slider);
}

static void on_slide(lv_event_t * e)
{
    const ui_slider_t * type = lv_event_get_user_data(e);
    lv_obj_t * slider = lv_event_get_current_target(e);
    lv_point_t point;
    lv_area_t area;
    lv_indev_get_point(lv_indev_get_act(), &point);
    lv_obj_get_coords(slider, &area);

    const int percent = (100 * (point.x - area.x1) + SLIDER_WIDTH / 2) / SLIDER_WIDTH;
    const int allowed = LV_CLAMP(type->lowest, percent, 100);
    if(allowed == shown_percent(slider)) return;
    show_percent(slider, allowed);
    type->moved(allowed);
}

static void add_part(lv_obj_t * slider, lv_color_t color, lv_coord_t radius, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * part = lv_obj_create(slider);
    lv_obj_remove_style_all(part);
    lv_obj_clear_flag(part, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(part, color, 0);
    lv_obj_set_style_bg_opa(part, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(part, radius, 0);
    lv_obj_set_size(part, width, height);
    lv_obj_set_y(part, (lv_coord_t)((SLIDER_HEIGHT - height) / 2));
}

lv_obj_t * ui_SettingsList_add_slider(lv_obj_t * list, const ui_slider_t * type)
{
    lv_obj_t * row = add_row(list, 2 * ROW_HEIGHT + ROW_GAP);
    /* The texts are where they are in the other rows */
    lv_obj_set_style_flex_track_place(row, LV_FLEX_ALIGN_START, 0);
    lv_obj_set_style_pad_top(row, (lv_coord_t)((ROW_HEIGHT - ui_font_mogra_20.line_height) / 2), 0);
    add_texts(row, type->label, "");

    lv_obj_t * slider = lv_obj_create(row);
    lv_obj_remove_style_all(slider);
    lv_obj_add_flag(slider, LV_OBJ_FLAG_IGNORE_LAYOUT);
    /* It keeps every drag that starts on it, which is then neither a swipe nor scrolls the list */
    lv_obj_clear_flag(slider, LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_ext_click_area(slider, 10);
    lv_obj_set_pos(slider, 0, (lv_coord_t)(58 - lv_obj_get_style_pad_top(row, 0)));
    lv_obj_set_size(slider, SLIDER_WIDTH, SLIDER_HEIGHT);
    lv_obj_add_event_cb(slider, on_slide, LV_EVENT_PRESSED, (void *)type);
    lv_obj_add_event_cb(slider, on_slide, LV_EVENT_PRESSING, (void *)type);

    /* Figma 58716:280, 58716:279, 58716:281, in the order of PART_LEVEL and so on */
    add_part(slider, ui_colors.accent, 9, 0, BAR_HEIGHT);
    add_part(slider, ui_colors.track, 9, 0, BAR_HEIGHT);
    add_part(slider, ui_colors.text_blue, 2, HANDLE_WIDTH, SLIDER_HEIGHT);
    show_percent(slider, type->lowest);

    place_rows(list);
    return row;
}

/* ---- Changing rows ---- */
/* Text 0 is the label and 1 the value. NULL if there is none */
static lv_obj_t * find_text(const lv_obj_t * row, int number)
{
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(row); i++) {
        lv_obj_t * child = lv_obj_get_child(row, (int32_t)i);
        if(lv_obj_check_type(child, &lv_label_class) && number-- == 0) return child;
    }
    return NULL;
}

static void set_text(lv_obj_t * label, const char * text)
{
    if(label && strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

void ui_SettingsRow_set_label(lv_obj_t * row, const char * label)
{
    set_text(find_text(row, 0), label);
}

void ui_SettingsRow_set_value(lv_obj_t * row, const char * value)
{
    set_text(find_text(row, 1), value);
}

void ui_SettingsRow_set_percent(lv_obj_t * row, int percent)
{
    lv_obj_t * slider = find_slider(row);
    if(percent != shown_percent(slider)) show_percent(slider, percent);
}

void ui_SettingsRow_set_marked(lv_obj_t * row, bool marked)
{
    if(marked == lv_obj_has_state(row, LV_STATE_CHECKED)) return;
    if(marked) lv_obj_add_state(row, LV_STATE_CHECKED);
    else lv_obj_clear_state(row, LV_STATE_CHECKED);
    lv_obj_set_style_text_color(find_text(row, 0), marked ? ui_colors.background : ui_colors.text, 0);
}

void ui_SettingsRow_set_visible(lv_obj_t * row, bool visible)
{
    if(visible == is_visible(row)) return;
    if(visible) lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
    place_rows(lv_obj_get_parent(row));
}
