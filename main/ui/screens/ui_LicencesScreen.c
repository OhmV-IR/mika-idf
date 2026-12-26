/* Not drawn in Figma: a list with the same rows as the other settings pages, and a page of text for each */
#include "../ui.h"

#include <string.h>

#include "../licences/ui_licences.h"

static int s_shown;  /* The licence that ui_LicenceScreen shows */

/* ---- The list ---- */
static lv_obj_t * s_list;       /* Valid only while the screen is open */
static lv_coord_t s_come_back;  /* Where the list was when a licence was opened from it */

static void on_licence(lv_event_t * e)
{
    s_shown = (int)((const ui_licence_t *)lv_event_get_user_data(e) - ui_licences);
    s_come_back = lv_obj_get_scroll_y(s_list);
    ui_open(&ui_LicenceScreen);
}

static void create_list(lv_obj_t * screen)
{
    s_list = ui_SettingsList_create(screen, "Licences");
    for(int i = 0; i < ui_licence_count; i++) {
        ui_SettingsList_add_open(s_list, NULL, ui_licences[i].name, NULL, on_licence, (void *)&ui_licences[i]);
    }
    ui_SettingsList_scroll_to(s_list, s_come_back);
    s_come_back = 0;
}

const ui_screen_t ui_LicencesScreen = {
    .name = "LicencesScreen",
    .create = create_list,
};

/* ---- One licence ----
 * The longest text is 46 KB and 30,000 px high. LVGL can only scroll 8,191 px, and would need more memory than it has.
 * So only a few blocks of lines exist, enough to fill the screen and what one movement of the finger adds. When a block
 * leaves the screen, all blocks get the text of the next one, and the list scrolls back by the height of one, which
 * cannot be seen. */
#define BLOCK_LINES   4
#define BLOCKS        10
#define TEXT_X        48
#define TEXT_WIDTH    264
#define TEXT_TOP      60   /* Of the first line, before scrolling */
#define TEXT_BOTTOM   90   /* Space below the last line, so that it can be read above the round edge */
#define LINE_SPACE    2
#define MOST_BLOCKS   600  /* In a text. The longest one has about 420 */

#define FONT          (&ui_font_mogra_15)

/* Valid only while the screen is open */
static lv_obj_t * s_page, * s_title, * s_blocks[BLOCKS];
static uint16_t * s_starts;  /* Where in the text each block starts */
static int s_known;          /* For how many blocks that is known, one more than were ever shown */
static int s_first;          /* The number of the block in s_blocks[0] */
static bool s_moving;        /* The blocks are being filled, so ignore that the page scrolls */

static lv_coord_t block_height(void)
{
    return (lv_coord_t)(BLOCK_LINES * (FONT->line_height + LINE_SPACE));
}

/* Where the block that starts at `start` ends, which is where the next one starts */
static uint32_t block_end(const char * text, uint32_t start)
{
    for(int line = 0; line < BLOCK_LINES && text[start]; line++) {
        start += _lv_txt_get_next_line(&text[start], FONT, 0, TEXT_WIDTH, NULL, LV_TEXT_FLAG_NONE);
    }
    return start;
}

static void fill_blocks(void)
{
    const char * text = ui_licences[s_shown].text;
    char part[BLOCK_LINES * 100 + 1];
    for(int i = 0; i < BLOCKS; i++) {
        const int number = s_first + i;
        const uint32_t start = s_starts[number];
        const uint32_t end = block_end(text, start);
        if(number + 1 == s_known && number + 1 < MOST_BLOCKS) s_starts[s_known++] = (uint16_t)end;

        const uint32_t length = LV_MIN(end - start, sizeof(part) - 1);
        memcpy(part, &text[start], length);
        part[length] = '\0';
        lv_label_set_text(s_blocks[i], part);
        if(length == 0) lv_obj_add_flag(s_blocks[i], LV_OBJ_FLAG_HIDDEN);  /* After the end */
        else lv_obj_clear_flag(s_blocks[i], LV_OBJ_FLAG_HIDDEN);
    }
    if(s_first == 0) lv_obj_clear_flag(s_title, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(s_title, LV_OBJ_FLAG_HIDDEN);
}

static bool has_more(void)
{
    const int next = s_first + BLOCKS;
    if(next + 1 >= MOST_BLOCKS) {
        UI_ERROR("The licence of %s is too long: increase MOST_BLOCKS", ui_licences[s_shown].name);
        return false;
    }
    return ui_licences[s_shown].text[s_starts[next]] != '\0';
}

static void on_scroll(lv_event_t * e)
{
    LV_UNUSED(e);
    if(s_moving) return;
    s_moving = true;
    const lv_coord_t height = block_height();
    lv_coord_t scrolled = lv_obj_get_scroll_y(s_page);
    int first = s_first;
    while(true) {
        if(scrolled > TEXT_TOP + 2 * height && has_more()) {
            s_first++;
            scrolled = (lv_coord_t)(scrolled - height);
        }
        else if(scrolled < TEXT_TOP + height && s_first > 0) {
            s_first--;
            scrolled = (lv_coord_t)(scrolled + height);
        }
        else break;
        fill_blocks();
    }
    if(first != s_first) lv_obj_scroll_by(s_page, 0, (lv_coord_t)((s_first - first) * height), LV_ANIM_OFF);
    s_moving = false;
}

static void create_page(lv_obj_t * screen)
{
    s_starts = lv_mem_alloc(MOST_BLOCKS * sizeof(s_starts[0]));
    if(!s_starts) return;
    s_starts[0] = 0;
    s_known = 1;
    s_first = 0;
    s_moving = false;

    s_page = lv_obj_create(screen);
    lv_obj_remove_style_all(s_page);
    lv_obj_set_size(s_page, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_style_pad_bottom(s_page, TEXT_BOTTOM, 0);
    lv_obj_set_scroll_dir(s_page, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_page, LV_SCROLLBAR_MODE_OFF);
    lv_obj_add_event_cb(s_page, on_scroll, LV_EVENT_SCROLL, NULL);

    s_title = ui_SettingsTitle_create(s_page, ui_licences[s_shown].name);

    for(int i = 0; i < BLOCKS; i++) {
        s_blocks[i] = lv_label_create(s_page);
        lv_obj_set_style_text_font(s_blocks[i], FONT, 0);
        lv_obj_set_style_text_color(s_blocks[i], ui_colors.text, 0);
        lv_obj_set_style_text_line_space(s_blocks[i], LINE_SPACE, 0);
        lv_obj_set_pos(s_blocks[i], TEXT_X, (lv_coord_t)(TEXT_TOP + i * block_height()));
        lv_obj_set_size(s_blocks[i], TEXT_WIDTH, block_height());
    }
    fill_blocks();
}

static void destroy_page(void)
{
    lv_mem_free(s_starts);
    s_starts = NULL;
}

#ifdef UI_SIM
const char * ui_LicenceScreen_block(int i)
{
    return i < BLOCKS && !lv_obj_has_flag(s_blocks[i], LV_OBJ_FLAG_HIDDEN) ? lv_label_get_text(s_blocks[i]) : NULL;
}

int ui_LicenceScreen_first_block(void) { return s_first; }
#endif

const ui_screen_t ui_LicenceScreen = {
    .name = "LicenceScreen",
    .create = create_page,
    .destroy = destroy_page,
};
