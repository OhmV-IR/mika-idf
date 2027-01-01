/* Figma: MessagesScreen:messages 129:257, :empty 129:258 and :unread 58774:975 */
#include "../ui.h"
#include "../ui_message_texts.h"

/* From one part of the list to the next */
#define FIRST_READ_Y   70   /* The first message */
#define FIRST_NEW_Y    58   /* The mark above it, if it is new */
#define MARK_PITCH     26   /* From a mark to its text */
#define BUTTON_GAP     8    /* Between a text and its button */
#define GAP            26   /* Below a text */
#define GAP_BUTTON     14   /* Below a button */
#define TEXT_SLACK     3    /* On each side: LVGL's letters are up to that much wider in a line than Figma's */
#define LIST_BOTTOM    300  /* Where a list that scrolls ends. The glass is too narrow below that for whole lines */

/* Where the texts are. The layers in Figma are lower than some of their texts, by so much as cut */
typedef struct {
    lv_coord_t x, width, cut;
} place_t;
static const place_t FIRST_READ = { 32, 298, 19 }, FIRST_NEW = { 35, 290, 0 }, OTHER = { 44, 273, 15 };

typedef struct {
    uint32_t id;
    bool is_new;  /* It was unread at some time since the screen opened */
} shown_t;

/* Valid only while the screen is open */
static lv_obj_t * s_list;
static shown_t s_shown[UI_MAILS_MAX];
static int s_count;
static bool s_unread;     /* Any of them, and the user has not seen it yet */
static lv_coord_t s_end;  /* Of the last message, from the top of the list */

#if CONFIG_MIKA_COLOURS_EARNED
static void on_colours(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_ColorPickerScreen);
}
#endif

/* A pill with a word in it: the mark and the button. Returns the label */
static lv_obj_t * add_pill(lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height, const lv_font_t * font,
                           const char * text, lv_coord_t text_y)
{
    lv_obj_t * pill = lv_obj_create(s_list);
    lv_obj_remove_style_all(pill);
    lv_obj_clear_flag(pill, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(pill, x, y);
    lv_obj_set_size(pill, width, height);
    lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(pill, ui_colors.text_blue, 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);

    lv_obj_t * label = lv_label_create(pill);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, ui_colors.background, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, text);
    lv_obj_set_pos(label, 0, text_y);
    lv_obj_set_width(label, width);
    return label;
}

/* Breaks the lines at spaces only, as Figma does. LVGL would also break after the colon of a :D and after a hyphen.
 * Returns the height of the text */
static lv_coord_t break_lines(lv_obj_t * label, lv_coord_t width)
{
    const lv_font_t * font = &ui_font_mogra_23;
    char * text = lv_label_get_text(label);  /* The label's own copy */
    char * line = text, * space = NULL;      /* The last space that the line can end at */
    for(char * c = text; ; c++) {
        if(*c != ' ' && *c != '\0') continue;
        if(space && lv_txt_get_width(line, (uint32_t)(c - line), font, 0, LV_TEXT_FLAG_NONE) > width) {
            *space = '\n';
            line = space + 1;
        }
        if(*c == '\0') break;
        space = c;
    }
    lv_obj_set_width(label, width);
    lv_label_set_text(label, NULL);  /* It has changed */
    lv_point_t size;
    lv_txt_get_size(&size, lv_label_get_text(label), font, 0, 0, width, LV_TEXT_FLAG_NONE);
    return size.y;
}

/* Returns where the next message starts */
static lv_coord_t add_mail(int i, const ui_mail_t * mail, lv_coord_t y)
{
    static const char * const NAMES[UI_MAILS_MAX] = {
        "Message1", "Message2", "Message3", "Message4", "Message5",
        "Message6", "Message7", "Message8", "Message9", "Message10",
    };
    const bool is_new = s_shown[i].is_new;
    if(is_new) {
        /* Figma 58774:980 and 58774:981 */
        lv_obj_t * label = add_pill(151, y, 58, 22, &ui_font_mogra_15, "New", 2);
        UI_NAME(lv_obj_get_parent(label), "NewMark");
        UI_NAME(label, "NewLabel");
        LV_UNUSED(label);
        y += MARK_PITCH;
    }

    /* Figma 112:284, 112:285, 58774:978 and 58774:979 */
    const place_t * place = i > 0 ? &OTHER : is_new ? &FIRST_NEW : &FIRST_READ;
    lv_obj_t * text = ui_add_text(s_list, &ui_style_text_body, mail->text, place->x, y, place->width, 0);
    lv_obj_set_x(text, -TEXT_SLACK);
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    const lv_coord_t height = break_lines(text, (lv_coord_t)(place->width + 2 * TEXT_SLACK));
    lv_obj_set_height(lv_obj_get_parent(text), (lv_coord_t)(height - place->cut));
    UI_NAME(lv_obj_get_parent(text), NAMES[i]);
    LV_UNUSED(NAMES);  /* Only named in the PC build */
    s_end = (lv_coord_t)(y + height);
#if CONFIG_MIKA_COLOURS_EARNED
    if(!mail->colours) return (lv_coord_t)(s_end + GAP);

    /* Figma 58774:982 and 58774:983 */
    const lv_coord_t button_height = 44;
    lv_obj_t * label = add_pill(95, (lv_coord_t)(s_end + BUTTON_GAP), 170, button_height, &ui_font_mogra_20,
                                UI_MESSAGE_COLOURS_BUTTON, 10);
    lv_obj_t * button = lv_obj_get_parent(label);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(button, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, on_colours, LV_EVENT_CLICKED, NULL);
    UI_NAME(button, "ColoursButton");
    UI_NAME(label, "ColoursLabel");
    s_end = (lv_coord_t)(s_end + BUTTON_GAP + button_height);
    return (lv_coord_t)(s_end + GAP_BUTTON);
#else
    return (lv_coord_t)(s_end + GAP);
#endif
}

static lv_obj_t * add_picture(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * picture = lv_img_create(s_list);
    lv_img_set_src(picture, image);
    lv_obj_set_pos(picture, x, y);
    return picture;
}

static void add_nothing(void)
{
    /* Figma 112:288 */
    lv_obj_t * text = ui_add_text(s_list, &ui_style_text_body, "You have no\nmessages :(", 88, 143, 188, 80);
    lv_obj_set_width(text, 188);
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    UI_NAME(lv_obj_get_parent(text), "EmptyText");

    /* Figma 116:385, 116:387 and 116:400 */
    lv_obj_t * mascot = add_picture(&ui_img_mascot_small, 249, 264);
    UI_NAME(mascot, "Mascot");
    lv_obj_t * speech = ui_add_text(s_list, &ui_style_text_label, "mine\nMine\nMINE!", 174, 218, 65, 62);
    lv_obj_add_style(speech, &ui_style_text_black, 0);
    lv_obj_set_width(speech, 65);
    lv_obj_set_style_text_align(speech, LV_TEXT_ALIGN_CENTER, 0);
    UI_NAME(lv_obj_get_parent(speech), "SpeechText");
    lv_obj_t * bubble = add_picture(&ui_img_bubble_messages, 145, 209);
    UI_NAME(bubble, "SpeechBubble");
    LV_UNUSED(mascot);
    LV_UNUSED(bubble);
}

/* Makes the list again. s_shown says which messages are new */
static void show(const ui_mail_t * mails, int count)
{
    const lv_coord_t scrolled = lv_obj_get_scroll_y(s_list), end = s_end;
    lv_obj_clean(s_list);

    /* Figma 110:282 and 112:289 */
    lv_obj_t * title = ui_CurvedTitle_create(s_list, &(ui_curved_title_t){
        .text = "Messages", .style = &ui_style_text_title, .size = 28.125f,
        .x = 97.875f, .y = count ? 15.75f : 19.125f, .width = 164.25f, .height = 100.125f,
    });
    UI_NAME(title, "ScreenTitle");
    LV_UNUSED(title);

    s_end = 0;
    if(!count) add_nothing();
    lv_coord_t y = count && s_shown[0].is_new ? FIRST_NEW_Y : FIRST_READ_Y;
    for(int i = 0; i < count; i++) y = add_mail(i, &mails[i], y);

    /* A list that fits does not scroll, so that a pull down on it still opens quick settings */
    if(s_end > LIST_BOTTOM) {
        lv_obj_add_flag(s_list, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t * space = lv_obj_create(s_list);  /* Below the last message */
        lv_obj_remove_style_all(space);
        lv_obj_clear_flag(space, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(space, 0, s_end);
        lv_obj_set_size(space, 1, LV_VER_RES - LIST_BOTTOM);
    }
    else lv_obj_clear_flag(s_list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_update_layout(s_list);
    /* New messages come at the top. What the user reads further down stays where it is */
    if(scrolled > 0) {
        const lv_coord_t most = LV_MAX(0, s_end - LIST_BOTTOM);
        lv_obj_scroll_to_y(s_list, LV_CLAMP(0, scrolled + s_end - end, most), LV_ANIM_OFF);
    }
}

void ui_MessagesScreen_set(const ui_mail_t * mails, int count)
{
    if(!ui_is_open(&ui_MessagesScreen)) return;
    count = LV_CLAMP(0, count, UI_MAILS_MAX);

    bool unread = false, changed = count != s_count;
    shown_t shown[UI_MAILS_MAX];
    for(int i = 0; i < count; i++) {
        shown[i] = (shown_t){ .id = mails[i].id, .is_new = mails[i].unread };
        for(int before = 0; before < s_count; before++) {
            if(s_shown[before].id == mails[i].id && s_shown[before].is_new) shown[i].is_new = true;
        }
        if(i >= s_count || s_shown[i].id != shown[i].id || s_shown[i].is_new != shown[i].is_new) changed = true;
        unread = unread || mails[i].unread;
    }
    if(changed) {
        for(int i = 0; i < count; i++) s_shown[i] = shown[i];
        s_count = count;
        show(mails, count);
    }
    s_unread = unread;
}

void ui_MessagesScreen_set_awake(bool awake)
{
    if(!awake || !ui_is_open(&ui_MessagesScreen) || !s_unread || ui_is_covered()) return;
    s_unread = false;
    ui_event_messages_read();
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_list = lv_obj_create(screen);
    lv_obj_remove_style_all(s_list);
    lv_obj_set_size(s_list, LV_HOR_RES, LV_VER_RES);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_list, LV_SCROLLBAR_MODE_OFF);
    s_unread = false;
    s_count = 0;  /* ui_event_opened() brings the messages */
    s_end = 0;
    show(NULL, 0);
}

const ui_screen_t ui_MessagesScreen = {
    .name = "MessagesScreen",
    .create = create,
};
