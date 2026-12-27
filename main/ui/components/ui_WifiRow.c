/* Figma: WifiRow 58730:457, with WifiSignal 58730:405 and WifiIcon/lock 58730:408 */
#include "../ui.h"

#include <string.h>

/* Where Figma has things in a row */
#define ROW_PAD        20   /* Of ui_style_row, where the children start */
#define SIGNAL_X       20
#define SIGNAL_Y       14
#define SIGNAL_SIZE    27
#define TEXT_X         57
#define NAME_Y         7
#define STATUS_Y       31
#define LOCK_SIZE      15
#define LOCK_Y         32
#define LOCK_GAP       4
#define NAME_WIDTH     195
#define NAME_WIDTH_BIN 157  /* Ends before the bin */
#define BIN_X          224
#define BIN_Y          8
#define BIN_SIZE       40

/* Where the bin is. Shared by all rows, because a style of its own takes each of them about 100 bytes of heap */
static lv_style_t s_bin_place;

static void draw_image(lv_draw_ctx_t * ctx, const lv_obj_t * row, const lv_img_dsc_t * image, lv_coord_t x,
                       lv_coord_t y, lv_coord_t size, lv_color_t color)
{
    lv_draw_img_dsc_t dsc;
    lv_draw_img_dsc_init(&dsc);
    dsc.recolor = color;
    dsc.recolor_opa = LV_OPA_COVER;
    lv_area_t area;
    area.x1 = (lv_coord_t)(row->coords.x1 + x);
    area.y1 = (lv_coord_t)(row->coords.y1 + y);
    area.x2 = (lv_coord_t)(area.x1 + size - 1);
    area.y2 = (lv_coord_t)(area.y1 + size - 1);
    lv_draw_img(ctx, &dsc, &area, image);
}

static void draw_text(lv_draw_ctx_t * ctx, const lv_obj_t * row, const char * text, const lv_font_t * font,
                      lv_color_t color, lv_coord_t x, lv_coord_t y)
{
    lv_draw_label_dsc_t dsc;
    lv_draw_label_dsc_init(&dsc);
    dsc.font = font;
    dsc.color = color;
    dsc.flag = LV_TEXT_FLAG_EXPAND;  /* One line */
    lv_area_t area;
    area.x1 = (lv_coord_t)(row->coords.x1 + x);
    area.y1 = (lv_coord_t)(row->coords.y1 + y);
    area.x2 = (lv_coord_t)(row->coords.x2);
    area.y2 = (lv_coord_t)(area.y1 + font->line_height - 1);
    lv_draw_label(ctx, &dsc, &area, text, NULL);
}

/* A name that does not fit is cut after any letter and gets dots. An lv_label would cut it after a space, "-" or "_",
 * which takes the end off many router names that only differ there */
static void cut_to_fit(char * text, size_t size, const char * name, lv_coord_t width)
{
    size_t length = strlen(name);
    lv_snprintf(text, (uint32_t)size, "%s", name);
    while(length > 0 && lv_txt_get_width(text, (uint32_t)strlen(text), &ui_font_mogra_20, 0, LV_TEXT_FLAG_EXPAND) > width) {
        do length--;
        while(length > 0 && ((unsigned char)name[length] & 0xC0) == 0x80);  /* Not in the middle of a UTF-8 letter */
        lv_snprintf(text + length, (uint32_t)(size - length), "...");
    }
}

static void draw(lv_event_t * e)
{
    static const lv_img_dsc_t * const PARTS[] = {  /* From the bottom up, so that the level is how many are lit */
        &ui_img_wifi_small_dot, &ui_img_wifi_small_inner_arc, &ui_img_wifi_small_outer_arc,
    };
    const lv_obj_t * row = lv_event_get_target(e);
    const ui_wifi_network_t * network = lv_obj_get_user_data((lv_obj_t *)row);
    if(!network) return;
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);

    for(int i = 0; i < 3; i++) {
        draw_image(ctx, row, PARTS[i], SIGNAL_X, SIGNAL_Y, SIGNAL_SIZE,
                   i < network->level ? ui_colors.icon : ui_colors.accent);
    }

    char name[sizeof(network->name) + 3];
    cut_to_fit(name, sizeof(name), network->name, network->saved ? NAME_WIDTH_BIN : NAME_WIDTH);
    draw_text(ctx, row, name, &ui_font_mogra_20, ui_colors.text, TEXT_X, NAME_Y);

    const char * status = network->connected ? "Connected"
                          : network->saved ? "Saved"
                          : !network->supported ? "Not supported"
                          : network->secured ? "Locked" : "Open";
    if(network->secured) draw_image(ctx, row, &ui_img_lock, TEXT_X, LOCK_Y, LOCK_SIZE, ui_colors.text_blue);
    draw_text(ctx, row, status, &ui_font_mogra_15, ui_colors.text_blue,
              (lv_coord_t)(TEXT_X + (network->secured ? LOCK_SIZE + LOCK_GAP : 0)), STATUS_Y);
}

lv_obj_t * ui_WifiRow_create(lv_obj_t * list, lv_event_cb_t tapped, void * user_data)
{
    lv_obj_t * row = ui_SettingsList_add_empty(list);
    lv_obj_add_style(row, &ui_style_row_pressed, LV_STATE_PRESSED);
    lv_obj_add_event_cb(row, draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(row, tapped, LV_EVENT_CLICKED, user_data);
    return row;
}

/* Figma: UsePhoneRow 58793:1168, a phone with its button */
static void draw_phone(lv_event_t * e)
{
    const lv_obj_t * row = lv_event_get_target(e);
    lv_draw_ctx_t * ctx = lv_event_get_draw_ctx(e);
    lv_draw_rect_dsc_t dsc;
    lv_draw_rect_dsc_init(&dsc);
    dsc.radius = 5;
    dsc.bg_opa = LV_OPA_TRANSP;
    dsc.border_width = 3;
    dsc.border_color = ui_colors.text_blue;
    lv_area_t area;
    area.x1 = (lv_coord_t)(row->coords.x1 + 25);
    area.y1 = (lv_coord_t)(row->coords.y1 + 13);
    area.x2 = (lv_coord_t)(area.x1 + 18 - 1);
    area.y2 = (lv_coord_t)(area.y1 + 30 - 1);
    lv_draw_rect(ctx, &dsc, &area);

    lv_draw_rect_dsc_init(&dsc);
    dsc.radius = LV_RADIUS_CIRCLE;
    dsc.bg_color = ui_colors.text_blue;
    area.x1 = (lv_coord_t)(area.x1 + 7);
    area.y1 = (lv_coord_t)(area.y1 + 21);
    area.x2 = (lv_coord_t)(area.x1 + 4 - 1);
    area.y2 = (lv_coord_t)(area.y1 + 4 - 1);
    lv_draw_rect(ctx, &dsc, &area);

    draw_text(ctx, row, "Use phone", &ui_font_mogra_20, ui_colors.text, TEXT_X, NAME_Y);
    draw_text(ctx, row, "Easier typing", &ui_font_mogra_15, ui_colors.text_blue, TEXT_X, STATUS_Y);
}

lv_obj_t * ui_WifiRow_create_phone(lv_obj_t * list, lv_event_cb_t tapped)
{
    lv_obj_t * row = ui_SettingsList_add_empty(list);
    lv_obj_add_style(row, &ui_style_row_pressed, LV_STATE_PRESSED);
    lv_obj_add_event_cb(row, draw_phone, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(row, tapped, LV_EVENT_CLICKED, NULL);
    return row;
}

static void add_bin(lv_obj_t * row, lv_event_cb_t forget, void * user_data)
{
    static bool made;
    if(!made) {
        made = true;
        lv_style_init(&s_bin_place);
        lv_style_set_x(&s_bin_place, BIN_X - ROW_PAD);
        lv_style_set_y(&s_bin_place, BIN_Y);
        lv_style_set_width(&s_bin_place, BIN_SIZE);
        lv_style_set_height(&s_bin_place, BIN_SIZE);
        lv_style_set_bg_img_src(&s_bin_place, &ui_img_forget);
    }

    lv_obj_t * bin = lv_obj_create(row);
    lv_obj_remove_style_all(bin);
    lv_obj_add_flag(bin, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_clear_flag(bin, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_style(bin, &ui_style_row_button, 0);
    lv_obj_add_style(bin, &ui_style_row_button_pressed, LV_STATE_PRESSED);
    lv_obj_add_style(bin, &s_bin_place, 0);
    lv_obj_set_ext_click_area(bin, BIN_Y);  /* Which makes it 56 x 56 */
    lv_obj_add_event_cb(bin, forget, LV_EVENT_CLICKED, user_data);
}

void ui_WifiRow_set(lv_obj_t * row, const ui_wifi_network_t * network, lv_event_cb_t forget, void * user_data)
{
    lv_obj_t * bin = lv_obj_get_child(row, 0);
    if(network->saved && !bin) add_bin(row, forget, user_data);
    else if(!network->saved && bin) lv_obj_del(bin);

    /* A network that cannot be joined does not look as if it could */
    if(network->supported || network->saved) lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    else lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_set_user_data(row, (void *)network);
    lv_obj_invalidate(row);
}
