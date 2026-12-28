/* Figma: PhoneSetupScreen 58790:1206 (waiting), 58790:1215 (phone-connected), 58790:1229 (joining) and 58790:1241
 * (failed). Starting has no frame, and looks like joining. */
#include "../ui.h"

#include <string.h>

#define STEP_MS 400  /* Each level of the signal, while joining */

/* The newest that ui_PhoneSetupScreen_set got */
static struct {
    ui_setup_state_t state;
    ui_wifi_state_t failure;
    char network[33], password[64], address[32], chosen[33];
} s_new;

/* Valid only while the screen is open */
static lv_obj_t * s_screen, * s_signal;  /* The signal is NULL unless it moves */
static lv_timer_t * s_timer;
static uint32_t s_since;  /* When it began to */
static enum { GOES_ON, GOES_BACK, HAS_JOINED } s_end;

/* ---- Parts ---- UI_NAME does nothing in normal firmware, and then a widget with only a name is unused */
static lv_obj_t * add_text(lv_style_t * style, const lv_font_t * font, lv_coord_t x, lv_coord_t y, lv_coord_t width,
                           lv_coord_t lines, const char * text)
{
    lv_obj_t * label = lv_label_create(s_screen);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, (lv_coord_t)(lines * font->line_height));
    lv_label_set_text(label, text);
    return label;
}

static void add_title(const char * text, lv_coord_t x, lv_coord_t y, lv_coord_t width)
{
    lv_obj_t * title = add_text(&ui_style_text_title, &ui_font_mogra_28, x, y, width, 1, text);
    UI_NAME(title, "Title");
    LV_UNUSED(title);
}

static void add_mascot(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * mascot = lv_img_create(s_screen);
    lv_img_set_src(mascot, image);
    lv_obj_set_pos(mascot, x, y);
    UI_NAME(mascot, "Mascot");
}

static lv_obj_t * add_signal(lv_coord_t y)
{
    lv_obj_t * signal = ui_WifiSignal_create(s_screen);
    lv_obj_set_pos(signal, 188, y);
    UI_NAME(signal, "WifiSymbol");
    return signal;
}

static void add_chosen(lv_coord_t y)
{
    lv_obj_t * network = add_text(&ui_style_text_body, &ui_font_mogra_23, 40, y, 280, 1, s_new.chosen);
    lv_obj_add_style(network, &ui_style_text_black, 0);
    UI_NAME(network, "NetworkName");
}

/* ---- The views ---- */
static void add_waiting(void)
{
    char text[128];
    /* Figma 58790:1208, 58790:1209. 29 x 29 modules of 5 pixels, for up to 42 letters */
    lv_obj_t * title = add_text(&ui_style_text_body, &ui_font_mogra_23, 80, 24, 200, 1, "Scan with phone");
    UI_NAME(title, "Title");
    LV_UNUSED(title);
    lv_snprintf(text, sizeof(text), "WIFI:T:WPA;S:%s;P:%s;;", s_new.network, s_new.password);
    ui_QrCode_set(ui_QrCode_create(s_screen, 55, 169, 145), text);

    /* Figma 58790:1211, 58790:1212 */
    lv_obj_t * network = add_text(&ui_style_text_label, &ui_font_mogra_19, 40, 232, 280, 1, s_new.network);
    lv_obj_add_style(network, &ui_style_text_black, 0);
    UI_NAME(network, "NetworkName");
    lv_snprintf(text, sizeof(text), "Password: %s", s_new.password);
    lv_obj_t * password = add_text(&ui_style_text_label, &ui_font_mogra_17, 40, 257, 280, 1, text);
    lv_obj_add_style(password, &ui_style_text_black, 0);
    UI_NAME(password, "NetworkPassword");
}

static void add_phone(void)
{
    /* Figma 58790:1217, 58790:1218, 58790:1227, 58790:1228 */
    add_title("Hello, phone!", 60, 40, 240);
    add_mascot(&ui_img_mascot3, 62, 88);
    lv_obj_t * message = add_text(&ui_style_text_body, &ui_font_mogra_23, 152, 122, 170, 3,
                                  "Choose your\nWi-Fi on\nyour phone.");
    lv_obj_add_style(message, &ui_style_text_black, 0);
    UI_NAME(message, "Message");

    char text[64];
    const char * start = strstr(s_new.address, "//");  /* Browsers add what comes before it, and it is shorter to type */
    lv_snprintf(text, sizeof(text), "No page? Open %s", start ? start + 2 : s_new.address);
    lv_obj_t * address = add_text(&ui_style_text_label, &ui_font_mogra_17, 40, 268, 280, 1, text);
    UI_NAME(address, "Address");
    LV_UNUSED(address);
}

static void add_joining(const char * title)
{
    /* Figma 58790:1231, 58790:1232, 58790:1234, 58790:1235. The picture has the turn of the mascot in it */
    add_title(title, 60, 68, 240);
    add_mascot(&ui_img_mascot5, 58, 112);
    s_signal = add_signal(104);
    ui_WifiSignal_set_level(s_signal, 1);
    s_since = lv_tick_get();
    add_chosen(224);
}

static void add_failed(void)
{
    /* Figma 58790:1243, 58790:1244, 58790:1245, 58790:1246 */
    const bool wrong_password = s_new.failure == UI_WIFI_WRONG_PASSWORD;
    add_title(wrong_password ? "Wrong password" : s_new.failure == UI_WIFI_NOT_FOUND ? "Not found" : "No answer", 50, 72, 260);
    add_mascot(&ui_img_mascot4, 72, 105);
    add_signal(102);
    lv_obj_t * mark = lv_img_create(s_screen);
    lv_img_set_src(mark, &ui_img_cross);
    lv_obj_set_style_img_recolor(mark, ui_colors.error, 0);
    lv_obj_set_style_img_recolor_opa(mark, LV_OPA_COVER, 0);
    lv_obj_set_pos(mark, 262, 158);
    UI_NAME(mark, "FailedMark");

    /* Figma 58790:1248, 58790:1249. The other message is longer. The round edge leaves 320 there */
    add_chosen(206);
    const lv_coord_t width = wrong_password ? 280 : 310;
    lv_obj_t * message = add_text(&ui_style_text_body, &ui_font_mogra_23, (360 - width) / 2, 234, width, 1,
                                  wrong_password ? "Check it on your phone." : "Try again on your phone.");
    UI_NAME(message, "Message");
    LV_UNUSED(message);
}

static void show(void)
{
    lv_obj_clean(s_screen);
    s_signal = NULL;
    switch(s_new.state) {
        case UI_SETUP_WAITING: add_waiting(); break;
        case UI_SETUP_PHONE: add_phone(); break;
        case UI_SETUP_JOINING: add_joining("Connecting..."); break;
        case UI_SETUP_FAILED: add_failed(); break;
        default: add_joining("One moment..."); break;
    }
}

static void on_timer(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    /* ui_back() would close an overlay instead, so that goes first */
    if(s_end != GOES_ON && !ui_has_overlay()) {
        if(s_end == HAS_JOINED) ui_replace(&ui_WifiStatusScreen);
        else ui_back();
        return;
    }
    if(s_signal) ui_WifiSignal_set_level(s_signal, (uint8_t)(1 + lv_tick_elaps(s_since) / STEP_MS % 3));
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_screen = screen;
    s_end = GOES_ON;
    lv_memset_00(&s_new, sizeof(s_new));
    s_new.failure = UI_WIFI_CONNECTING;
    show();
    s_timer = lv_timer_create(on_timer, 100, NULL);
    ui_event_setup_on();
}

static void destroy(void)
{
    lv_timer_del(s_timer);
    ui_event_setup_off();
}

/* Returns whether it is another text */
static bool keep(char * kept, size_t size, const char * text)
{
    if(strncmp(kept, text, size - 1) == 0) return false;
    lv_snprintf(kept, size, "%s", text);
    return true;
}

void ui_PhoneSetupScreen_set(const ui_setup_t * setup)
{
    if(!ui_is_open(&ui_PhoneSetupScreen)) return;
    const ui_wifi_state_t failure = setup->state == UI_SETUP_FAILED ? setup->failure : UI_WIFI_CONNECTING;
    bool changed = s_new.state != setup->state || s_new.failure != failure;
    s_new.state = setup->state;
    s_new.failure = failure;
    changed |= keep(s_new.network, sizeof(s_new.network), setup->network);
    changed |= keep(s_new.password, sizeof(s_new.password), setup->password);
    changed |= keep(s_new.address, sizeof(s_new.address), setup->address);
    changed |= keep(s_new.chosen, sizeof(s_new.chosen), setup->chosen);
    if(changed) show();
}

void ui_PhoneSetupScreen_ended(bool joined)
{
    /* The timer closes it, because this may be called while the screen manager is busy opening a screen */
    if(ui_is_open(&ui_PhoneSetupScreen)) s_end = joined ? HAS_JOINED : GOES_BACK;
}

const ui_screen_t ui_PhoneSetupScreen = {
    .name = "PhoneSetupScreen",
    .create = create,
    .destroy = destroy,
};
