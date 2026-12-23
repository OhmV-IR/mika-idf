#include "../ui.h"

#if defined(UI_SIM) || CONFIG_UI_KEYBOARD_TEST

#include <string.h>

/* 16 characters, from every page of the keyboard */
#define PASSWORD "Blue7!kite_42#mQ"
#define TRIES    3

static int s_tries;
static uint32_t s_start;
static lv_obj_t * s_results;  /* Valid only while the screen is open */

static void on_confirmed(const char * text)
{
    const unsigned seconds = lv_tick_elaps(s_start) / 1000;
    if(s_tries == TRIES) {
        s_tries = 0;
        lv_label_set_text(s_results, "");
    }
    s_tries++;
    lv_label_ins_text(s_results, LV_LABEL_POS_LAST, s_tries > 1 ? "\n" : "");
    char result[32];
    lv_snprintf(result, sizeof(result), "%d: %s, %u s", s_tries, strcmp(text, PASSWORD) == 0 ? "right" : "wrong", seconds);
    lv_label_ins_text(s_results, LV_LABEL_POS_LAST, result);
}

static void on_tap(lv_event_t * e)
{
    LV_UNUSED(e);
    static const ui_keyboard_t keyboard = {
        .prompt = PASSWORD, .max_length = 63, .password = true, .confirmed = on_confirmed,
    };
    s_start = lv_tick_get();
    ui_KeyboardScreen_open(&keyboard);
}

static lv_obj_t * add_text(lv_obj_t * screen, lv_style_t * style, const char * text, lv_coord_t y)
{
    lv_obj_t * label = lv_label_create(screen);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, text);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
    return label;
}

static void create(lv_obj_t * screen)
{
    s_tries = 0;
    add_text(screen, &ui_style_text_title, "Keyboard test", 50);
    add_text(screen, &ui_style_text_label, "Type this 3 times:", 100);
    lv_obj_add_style(add_text(screen, &ui_style_text_body, PASSWORD, 125), &ui_style_text_black, 0);
    add_text(screen, &ui_style_text_label, "Tap to start each time", 165);
    s_results = add_text(screen, &ui_style_text_body, "", 210);
    lv_obj_add_event_cb(screen, on_tap, LV_EVENT_CLICKED, NULL);
}

const ui_screen_t ui_KeyboardTestScreen = {
    .name = "KeyboardTestScreen",
    .create = create,
};

#endif
