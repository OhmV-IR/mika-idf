#include "../ui.h"

#include <string.h>

/* The lines of the frame. Six fit, and with more the list scrolls and stops at whole lines */
#define LIST_X        61
#define LIST_Y        88
#define LIST_WIDTH    180
#define ROW_HEIGHT    32
#define ROWS_SHOWN    6
#define LIST_HEIGHT   (ROWS_SHOWN * ROW_HEIGHT)

static struct {
    uint32_t id;
    char text[UI_TODO_LENGTH + 1];  /* As typed, because the line shows it in capitals and may cut it off */
    bool ticked;
} s_items[UI_TODO_MAX];
static int s_count;
static uint32_t s_editing;  /* The id of the item whose text the keyboard has */
static bool s_adding;       /* An item was added, so show the end of the list once it is there */

/* Valid only while the screen is open */
static lv_obj_t * s_list;
static lv_obj_t * s_nothing;  /* Shown while there are no items. Not in Figma */

/* ---- What the user does ---- */
static void on_added(const char * text)
{
    if(text[strspn(text, " ")] == '\0') return;
    s_adding = true;
    ui_event_todo_add(text);
}

static void on_edited(const char * text)
{
    ui_event_todo_edit(s_editing, text);
}

static void on_add(lv_event_t * e)
{
    LV_UNUSED(e);
    if(s_count >= UI_TODO_MAX) {
        ui_event_todo_full();
        return;
    }
    ui_KeyboardScreen_open(&(ui_keyboard_t){ .prompt = "New to-do", .max_length = UI_TODO_LENGTH, .confirmed = on_added });
}

static int index_of(const lv_obj_t * row)
{
    return (int)lv_obj_get_index(row);
}

static void on_hold(lv_event_t * e)
{
    const int i = index_of(lv_event_get_target(e));
    s_editing = s_items[i].id;
    /* It also keeps the finger that is still down from ticking the line when it lifts */
    ui_KeyboardScreen_open(&(ui_keyboard_t){
        .prompt = "Edit to-do\nClear it to delete",
        .text = s_items[i].text,
        .max_length = UI_TODO_LENGTH,
        .confirmed = on_edited,
    });
}

static void on_tick(lv_event_t * e)
{
    const lv_obj_t * row = lv_event_get_target(e);
    const int i = index_of(row);
    s_items[i].ticked = ui_CheckRow_is_ticked(row);
    ui_event_todo_tick(s_items[i].id, s_items[i].ticked);
}

/* ---- Showing the list ---- */
static lv_obj_t * add_row(int i)
{
    /* Figma 58698:327 to 58698:342 */
    static const char * const NAMES[UI_TODO_MAX] = {
        "ToDoItem1",  "ToDoItem2",  "ToDoItem3",  "ToDoItem4",  "ToDoItem5",  "ToDoItem6",  "ToDoItem7",
        "ToDoItem8",  "ToDoItem9",  "ToDoItem10", "ToDoItem11", "ToDoItem12", "ToDoItem13", "ToDoItem14",
        "ToDoItem15", "ToDoItem16", "ToDoItem17", "ToDoItem18", "ToDoItem19", "ToDoItem20",
    };
    lv_obj_t * row = ui_CheckRow_create(s_list, "", false);
    lv_obj_set_pos(row, 0, (lv_coord_t)(i * ROW_HEIGHT));
    lv_obj_set_width(row, LIST_WIDTH);
    ui_CheckRow_cut_long_text(row);
    lv_obj_add_event_cb(row, on_tick, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(row, on_hold, LV_EVENT_LONG_PRESSED, NULL);
    UI_NAME(row, NAMES[i]);
    LV_UNUSED(NAMES);  /* Only named in the PC build */
    return row;
}

/* Changes the lines that are there, so that the list stays where the user scrolled it to */
static void show(void)
{
    while((int)lv_obj_get_child_cnt(s_list) > s_count) lv_obj_del(lv_obj_get_child(s_list, -1));
    for(int i = 0; i < s_count; i++) {
        lv_obj_t * row = i < (int)lv_obj_get_child_cnt(s_list) ? lv_obj_get_child(s_list, i) : add_row(i);
        /* In capitals, as Figma shows it */
        char text[UI_TODO_LENGTH + 1];
        for(size_t c = 0; c < sizeof(text); c++) {
            const char letter = s_items[i].text[c];
            text[c] = letter >= 'a' && letter <= 'z' ? (char)(letter - 'a' + 'A') : letter;
        }
        ui_CheckRow_set(row, text, s_items[i].ticked);
        /* The list stops with one of these lines at the top. At a later one it would have empty space below it */
        if(i <= s_count - ROWS_SHOWN) lv_obj_add_flag(row, LV_OBJ_FLAG_SNAPPABLE);
        else lv_obj_clear_flag(row, LV_OBJ_FLAG_SNAPPABLE);
    }

    if(s_count == 0) lv_obj_clear_flag(s_nothing, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_nothing, LV_OBJ_FLAG_HIDDEN);

    /* A list that fits does not scroll, so that a pull down on it still opens quick settings */
    if(s_count > ROWS_SHOWN) lv_obj_add_flag(s_list, LV_OBJ_FLAG_SCROLLABLE);
    else lv_obj_clear_flag(s_list, LV_OBJ_FLAG_SCROLLABLE);
    const lv_coord_t end = (lv_coord_t)(LV_MAX(0, s_count - ROWS_SHOWN) * ROW_HEIGHT);
    lv_obj_update_layout(s_list);
    if(lv_obj_get_scroll_y(s_list) > end) lv_obj_scroll_to_y(s_list, end, LV_ANIM_OFF);
}

void ui_ToDoScreen_set(const ui_todo_t * items, int count)
{
    if(!ui_is_open(&ui_ToDoScreen)) return;
    const int before = s_count;
    s_count = LV_CLAMP(0, count, UI_TODO_MAX);
    for(int i = 0; i < s_count; i++) {
        s_items[i].id = items[i].id;
        lv_snprintf(s_items[i].text, sizeof(s_items[i].text), "%s", items[i].text);
        s_items[i].ticked = items[i].ticked;
    }
    show();

    if(s_adding && s_count > before) {
        s_adding = false;
        lv_obj_scroll_to_y(s_list, (lv_coord_t)(LV_MAX(0, s_count - ROWS_SHOWN) * ROW_HEIGHT), LV_ANIM_OFF);
    }
}

static lv_obj_t * add_picture(lv_obj_t * screen, const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * picture = lv_img_create(screen);
    lv_img_set_src(picture, image);
    lv_obj_set_pos(picture, x, y);
    return picture;
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_count = 0;  /* ui_event_opened() brings the list */
    s_adding = false;

    /* Figma 102:276 */
    lv_obj_t * title = ui_CurvedTitle_create(screen, &(ui_curved_title_t){
        .text = "TO DO LIST", .style = &ui_style_text_label, .size = 16.875f,
        .x = 95.625f, .y = 15.75f, .width = 168.75f, .height = 112.5f,
    });
    UI_NAME(title, "ScreenTitle");
    LV_UNUSED(title);  /* Only named in the PC build */

    s_list = lv_obj_create(screen);
    lv_obj_remove_style_all(s_list);
    lv_obj_set_pos(s_list, LIST_X, LIST_Y);
    lv_obj_set_size(s_list, LIST_WIDTH, LIST_HEIGHT);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    lv_obj_set_scroll_snap_y(s_list, LV_SCROLL_SNAP_START);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);

    s_nothing = lv_label_create(screen);
    lv_obj_add_style(s_nothing, &ui_style_text_label, 0);
    lv_label_set_text_static(s_nothing, "NOTHING TO DO YET");
    lv_obj_set_pos(s_nothing, LIST_X, LIST_Y + 6);

    /* Figma 58699:235, 58699:236 and 58699:237. Their words are part of the picture, because they are turned */
    lv_obj_t * mascot = add_picture(screen, &ui_img_todo_mascot, 244, 94);
    UI_NAME(mascot, "Mascot");
    lv_obj_t * bubble = add_picture(screen, &ui_img_todo_bubble, 238, 150);
    UI_NAME(bubble, "SpeechBubble");
    lv_obj_t * words = add_picture(screen, &ui_img_todo_weee, 251, 161);
    lv_obj_set_style_img_recolor(words, ui_colors.text, 0);
    lv_obj_set_style_img_recolor_opa(words, LV_OPA_COVER, 0);
    UI_NAME(words, "SpeechText");
    LV_UNUSED(mascot);
    LV_UNUSED(bubble);

    /* Figma 36:979 */
    lv_obj_t * keyboard = add_picture(screen, &ui_img_keyboard, 237, 273);
    lv_obj_set_style_img_recolor(keyboard, ui_colors.accent, 0);
    lv_obj_set_style_img_recolor_opa(keyboard, LV_OPA_COVER, 0);
    lv_obj_add_flag(keyboard, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(keyboard, 8);
    lv_obj_add_event_cb(keyboard, on_add, LV_EVENT_CLICKED, NULL);
    UI_NAME(keyboard, "KeyboardButton");

    show();
}

const ui_screen_t ui_ToDoScreen = {
    .name = "ToDoScreen",
    .create = create,
};
