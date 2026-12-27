/* Figma: UploadScreen 58752:643 (ready), 58752:650 (uploading), 58752:661 (hotspot) and 58752:670 (no-card).
 * Looking for a network and a card that cannot be read have no frame. */
#include "../ui.h"

#include <string.h>

#define STEP_MS   400   /* Each level of the signal, while looking for a network */
#define STAYS_MS  3000  /* The progress stays this long after a file, in case another one follows */

typedef enum { VIEW_NONE, VIEW_STARTING, VIEW_READY, VIEW_HOTSPOT, VIEW_PROGRESS, VIEW_NO_CARD, VIEW_UNREADABLE } view_t;

/* One for each ui_upload_state_t */
static const view_t VIEWS[] = {
    [UI_UPLOAD_STARTING] = VIEW_STARTING,
    [UI_UPLOAD_READY] = VIEW_READY,
    [UI_UPLOAD_HOTSPOT] = VIEW_HOTSPOT,
    [UI_UPLOAD_RECEIVING] = VIEW_PROGRESS,
    [UI_UPLOAD_NO_CARD] = VIEW_NO_CARD,
    [UI_UPLOAD_UNREADABLE_CARD] = VIEW_UNREADABLE,
};

/* The newest that ui_UploadScreen_set got */
static struct {
    view_t view;
    char address[32], pin[12], network[33], password[64], file[128];
    int percent, files;
} s_new;

/* Valid only while the screen is open. Those that the present view does not have are NULL */
static lv_obj_t * s_screen, * s_signal, * s_qr, * s_address, * s_pin, * s_network, * s_password;
static lv_obj_t * s_file, * s_bar, * s_percent, * s_files;
static lv_timer_t * s_timer;
static view_t s_view;
static uint32_t s_since;     /* When the view began to show */
static uint32_t s_received;  /* When a file was last arriving */
static bool s_stopped;

/* ---- Parts ---- UI_NAME does nothing in normal firmware, and then a widget with only a name is unused */
static lv_obj_t * add_text(lv_style_t * style, const lv_font_t * font, lv_coord_t y, lv_coord_t width, lv_coord_t lines,
                           const char * text)
{
    lv_obj_t * label = lv_label_create(s_screen);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(label, (lv_coord_t)((LV_HOR_RES - width) / 2), y);
    lv_obj_set_size(label, width, (lv_coord_t)(lines * font->line_height));
    lv_label_set_text(label, text);
    return label;
}

static void add_title(const char * text, lv_coord_t y)
{
    lv_obj_t * title = add_text(&ui_style_text_title, &ui_font_mogra_28, y, 240, 1, text);
    UI_NAME(title, "Title");
    LV_UNUSED(title);
}

static void add_message(const char * text, lv_coord_t y)
{
    lv_obj_t * message = add_text(&ui_style_text_body, &ui_font_mogra_23, y, 280, 2, text);
    UI_NAME(message, "Message");
    LV_UNUSED(message);
}

static lv_obj_t * add_image(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * img = lv_img_create(s_screen);
    lv_img_set_src(img, image);
    lv_obj_set_pos(img, x, y);
    return img;
}

static lv_obj_t * add_box(lv_obj_t * parent, lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_size(box, width, height);
    return box;
}

/* The white card has a border as Figma draws it, which a camera needs. modules is the size of the code on it */
static void add_qr(lv_coord_t y, lv_coord_t size, lv_coord_t modules)
{
    lv_obj_t * card = add_box(s_screen, (lv_coord_t)((LV_HOR_RES - size) / 2), y, size, size);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_bg_color(card, lv_color_white(), 0);  /* Not from the theme: a code must be black on white */
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    UI_NAME(card, "QrCode");

    s_qr = lv_qrcode_create(card, modules, lv_color_black(), lv_color_white());
    lv_obj_center(s_qr);
}

static void set_qr(const char * text)
{
    if(lv_qrcode_update(s_qr, text, (uint32_t)strlen(text)) != LV_RES_OK) UI_ERROR("No QR code for %s", text);
}

/* ---- The views ---- */
static void add_ready(void)
{
    /* Figma 58752:645, 58752:646, 58752:648, 58752:649. 25 x 25 modules of 5 pixels, for up to 26 letters */
    add_title("Upload music", 30);
    add_qr(72, 155, 125);
    s_address = add_text(&ui_style_text_label, &ui_font_mogra_19, 234, 280, 1, "");
    lv_obj_add_style(s_address, &ui_style_text_black, 0);
    UI_NAME(s_address, "Address");
    s_pin = add_text(&ui_style_text_title, &ui_font_mogra_28, 261, 240, 1, "");
    UI_NAME(s_pin, "Pin");
}

static void add_hotspot(void)
{
    /* Figma 58752:663, 58752:664. 29 x 29 modules of 4 pixels, for up to 42 letters */
    lv_obj_t * title = add_text(&ui_style_text_body, &ui_font_mogra_23, 20, 200, 1, "Join my Wi-Fi");
    UI_NAME(title, "Title");
    LV_UNUSED(title);
    add_qr(52, 140, 116);
    /* Figma 58752:666, 58752:667 */
    s_network = add_text(&ui_style_text_label, &ui_font_mogra_19, 196, 280, 1, "");
    lv_obj_add_style(s_network, &ui_style_text_black, 0);
    UI_NAME(s_network, "NetworkName");
    s_password = add_text(&ui_style_text_label, &ui_font_mogra_17, 220, 280, 1, "");
    lv_obj_add_style(s_password, &ui_style_text_black, 0);
    UI_NAME(s_password, "NetworkPassword");
    /* Figma 58752:668, 58752:669 */
    s_address = add_text(&ui_style_text_label, &ui_font_mogra_17, 247, 280, 1, "");
    UI_NAME(s_address, "Address");
    s_pin = add_text(&ui_style_text_body, &ui_font_mogra_23, 270, 240, 1, "");
    UI_NAME(s_pin, "Pin");
}

/* Figma 58752:653 and 58752:654, which is turned by 7 degrees. Figma gives the place of its turned corner, 13 pixels below
 * the top of what it covers. The picture has the turn in it, so it starts that much higher */
static void add_uploading_mascot(void)
{
    lv_obj_t * mascot = add_box(s_screen, 122, 80, 117, 97);
    UI_NAME(mascot, "Mascot");
    lv_obj_t * turned = add_box(mascot, 0, 13, 117, 97);
    lv_obj_add_flag(turned, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    UI_NAME(turned, "MascotImage");
    lv_obj_t * picture = lv_img_create(turned);
    lv_img_set_src(picture, &ui_img_mascot5);
    lv_obj_set_pos(picture, 0, -13);
}

static void add_progress(void)
{
    /* Figma 58752:652 */
    add_title("Uploading...", 40);
    add_uploading_mascot();
    /* Figma 58752:655 */
    s_file = add_text(&ui_style_text_label, &ui_font_mogra_19, 180, 280, 1, "");
    lv_obj_add_style(s_file, &ui_style_text_black, 0);
    UI_NAME(s_file, "FileName");

    /* Figma 58752:656 */
    s_bar = lv_bar_create(s_screen);
    lv_obj_remove_style_all(s_bar);
    lv_obj_clear_flag(s_bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(s_bar, 60, 213);
    lv_obj_set_size(s_bar, 240, 14);
    lv_obj_set_style_radius(s_bar, 7, 0);
    lv_obj_set_style_bg_color(s_bar, ui_colors.track, 0);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(s_bar, 7, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_bar, ui_colors.accent, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, LV_PART_INDICATOR);
    UI_NAME(s_bar, "ProgressBar");

    /* Figma 58752:659, 58752:660 */
    s_percent = add_text(&ui_style_text_body, &ui_font_mogra_23, 236, 200, 1, "");
    UI_NAME(s_percent, "Percent");
    s_files = add_text(&ui_style_text_label, &ui_font_mogra_17, 272, 220, 1, "");
    UI_NAME(s_files, "AddedCount");
}

static void add_no_card(bool unreadable)
{
    /* Figma 58752:672, 58752:673, 58752:674, 58752:676, 58752:678 */
    add_title(unreadable ? "Card problem" : "No SD card", 44);
    lv_obj_t * mascot = add_image(&ui_img_mascot4, 72, 86);
    UI_NAME(mascot, "Mascot");
    LV_UNUSED(mascot);
    lv_obj_t * card = add_image(&ui_img_sd_card, 190, 94);
    lv_obj_set_style_img_recolor(card, ui_colors.icon, 0);
    lv_obj_set_style_img_recolor_opa(card, LV_OPA_COVER, 0);
    UI_NAME(card, "SdCardIcon");
    lv_obj_t * mark = add_image(&ui_img_cross, 254, 148);
    lv_obj_set_style_img_recolor(mark, ui_colors.error, 0);
    lv_obj_set_style_img_recolor_opa(mark, LV_OPA_COVER, 0);
    UI_NAME(mark, "NoCardMark");
    add_message(unreadable ? "Use a FAT32 card\nto add music." : "Put one in\nto add music.", 208);
}

/* Like WifiListScreen while it scans */
static void add_starting(void)
{
    add_title("Upload music", 40);
    s_signal = ui_WifiSignal_create(s_screen);
    lv_obj_set_pos(s_signal, 200, 92);
    ui_WifiSignal_set_level(s_signal, 1);
    add_image(&ui_img_mascot2, 28, 104);
    add_message("Looking for\nWi-Fi...", 224);
}

static void set_text(lv_obj_t * label, const char * text)
{
    if(label && strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

/* Text and progress that belong to the present view */
static void fill_in(void)
{
    char text[96];
    set_text(s_address, s_new.address);
    lv_snprintf(text, sizeof(text), "PIN %.3s %s", s_new.pin, strlen(s_new.pin) > 3 ? s_new.pin + 3 : "");
    set_text(s_pin, text);
    set_text(s_network, s_new.network);
    lv_snprintf(text, sizeof(text), "Password: %s", s_new.password);
    set_text(s_password, text);

    if(s_view == VIEW_PROGRESS) {
        /* set_text would not see that a long name is the same, because LONG_DOT writes into the label's text */
        if(s_new.file[0] != '\0') lv_label_set_text(s_file, s_new.file);
        lv_bar_set_value(s_bar, s_new.percent, LV_ANIM_OFF);
        lv_label_set_text_fmt(s_percent, "%d%%", s_new.percent);
        if(s_new.files == 0) lv_label_set_text_static(s_files, "");
        else lv_label_set_text_fmt(s_files, s_new.files == 1 ? "%d file added" : "%d files added", s_new.files);
    }
}

static void fill_in_qr(void)
{
    char text[128];
    if(s_view == VIEW_READY) {
        set_qr(s_new.address);
    }
    else if(s_view == VIEW_HOTSPOT) {
        /* The name and password have none of the letters that would need a backslash */
        lv_snprintf(text, sizeof(text), "WIFI:T:WPA;S:%s;P:%s;;", s_new.network, s_new.password);
        set_qr(text);
    }
}

static void show_view(view_t view)
{
    lv_obj_clean(s_screen);
    s_signal = s_qr = s_address = s_pin = s_network = s_password = s_file = s_bar = s_percent = s_files = NULL;
    s_view = view;
    s_since = lv_tick_get();
    switch(view) {
        case VIEW_READY: add_ready(); break;
        case VIEW_HOTSPOT: add_hotspot(); break;
        case VIEW_PROGRESS: add_progress(); break;
        case VIEW_NO_CARD: add_no_card(false); break;
        case VIEW_UNREADABLE: add_no_card(true); break;
        default: add_starting(); break;
    }
}

static void catch_up(void)
{
    const bool stays = s_view == VIEW_PROGRESS && s_new.view != VIEW_PROGRESS && s_new.view != VIEW_NO_CARD &&
                       s_new.view != VIEW_UNREADABLE && lv_tick_elaps(s_received) < STAYS_MS;
    if(!stays && s_view != s_new.view) {
        show_view(s_new.view);
        fill_in_qr();
    }
    fill_in();
}

static void on_timer(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    /* ui_back() would close an overlay instead, so that goes first */
    if(s_stopped && !ui_has_overlay()) {
        ui_back();
        return;
    }
    if(s_view != s_new.view) catch_up();
    if(s_signal) ui_WifiSignal_set_level(s_signal, (uint8_t)(1 + lv_tick_elaps(s_since) / STEP_MS % 3));
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_screen = screen;
    s_stopped = false;
    lv_memset_00(&s_new, sizeof(s_new));
    s_new.view = VIEW_STARTING;
    show_view(VIEW_STARTING);
    s_timer = lv_timer_create(on_timer, 100, NULL);
    ui_event_upload_on();
}

static void destroy(void)
{
    lv_timer_del(s_timer);
    ui_event_upload_off();
}

void ui_UploadScreen_set(const ui_upload_t * upload)
{
    if(!ui_is_open(&ui_UploadScreen)) return;
    char address[sizeof(s_new.address)], password[sizeof(s_new.password)];
    lv_memcpy(address, s_new.address, sizeof(address));
    lv_memcpy(password, s_new.password, sizeof(password));

    if(s_new.view == VIEW_PROGRESS) s_received = lv_tick_get();
    s_new.view = VIEWS[upload->state];
    lv_snprintf(s_new.address, sizeof(s_new.address), "%s", upload->address);
    lv_snprintf(s_new.pin, sizeof(s_new.pin), "%s", upload->pin);
    lv_snprintf(s_new.network, sizeof(s_new.network), "%s", upload->network);
    lv_snprintf(s_new.password, sizeof(s_new.password), "%s", upload->password);
    lv_snprintf(s_new.file, sizeof(s_new.file), "%s", upload->file);
    s_new.percent = LV_CLAMP(0, upload->percent, 100);
    s_new.files = upload->files;

    const view_t before = s_view;
    catch_up();
    if(s_view == before && (strcmp(address, s_new.address) != 0 || strcmp(password, s_new.password) != 0)) fill_in_qr();
}

void ui_UploadScreen_stopped(void)
{
    /* The timer goes back, because this may be called while the screen manager is busy opening a screen */
    if(ui_is_open(&ui_UploadScreen)) s_stopped = true;
}

const ui_screen_t ui_UploadScreen = {
    .name = "UploadScreen",
    .create = create,
    .destroy = destroy,
};
