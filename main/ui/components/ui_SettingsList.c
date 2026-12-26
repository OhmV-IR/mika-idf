/* Figma: SettingsRow 58716:282, whose description has the sizes and says how rows move at the round edge */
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

/* How far the list can scroll */
static lv_coord_t furthest(const lv_obj_t * list)
{
    lv_coord_t rows_end = 0;
    for(uint32_t i = FIRST_ROW; i < lv_obj_get_child_cnt(list); i++) {
        const lv_obj_t * row = lv_obj_get_child(list, (int32_t)i);
        if(is_visible(row)) rows_end = lv_obj_get_style_y(row, 0) + lv_obj_get_style_height(row, 0);
    }
    return LV_MAX(0, rows_end - (LIST_BOTTOM - LIST_TOP));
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

static void on_scroll(lv_event_t * e)
{
    shift_rows(lv_event_get_target(e));
}

void ui_SettingsList_scroll_to(lv_obj_t * list, lv_coord_t y)
{
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list, LV_CLAMP(0, y, furthest(list)), LV_ANIM_OFF);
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
    lv_obj_set_pos(label, 60, (lv_coord_t)(15 + ui_font_mogra_28.line_height - fonts[size]->line_height));
    UI_NAME(label, "Title");
    return label;
}

static lv_obj_t * create_list(lv_obj_t * screen, const char * title, bool with_mascot)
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
    UI_NAME(list, "List");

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
    return create_list(screen, title, true);
}

lv_obj_t * ui_SettingsList_create_plain(lv_obj_t * screen, const char * title)
{
    return create_list(screen, title, false);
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
