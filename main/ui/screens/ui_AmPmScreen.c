/* Figma 58768:889 */
#include "../ui.h"

static int s_hour = 2, s_minute = 41, s_marked = 1;  /* As in Figma, for a screenshot of the device */
static void (*s_next)(bool pm);

static void on_choice(lv_event_t * e)
{
    s_marked = (int)(uintptr_t)lv_event_get_user_data(e);
    if(s_next) s_next(s_marked == 1);  /* The screen may be closed when this returns */
}

static void create(lv_obj_t * screen)
{
    char title[16];
    lv_snprintf(title, sizeof(title), "%d:%02d", s_hour, s_minute);
    lv_obj_t * list = ui_SettingsList_create(screen, title);

    /* The two rows are in the middle of the screen, where the second and third of a list are */
    lv_obj_set_style_bg_opa(ui_SettingsList_add_empty(list), LV_OPA_TRANSP, 0);

    static const char * const LABELS[2] = {"AM", "PM"};
    static const char * const LAYERS[2] = {"AmRow", "PmRow"};
    for(int pm = 0; pm < 2; pm++) {
        lv_obj_t * row = ui_SettingsList_add_choice(list, LABELS[pm], on_choice,
                                                    (void *)(uintptr_t)pm);  // NOLINT(performance-no-int-to-ptr): only kept, never followed
        UI_NAME(row, LAYERS[pm]);
        LV_UNUSED(LAYERS);
        if(pm != s_marked) continue;
        lv_obj_t * tick = lv_img_create(row);
        lv_img_set_src(tick, &ui_img_tick);
        lv_obj_set_style_img_recolor(tick, ui_colors.text_blue, 0);
        lv_obj_set_style_img_recolor_opa(tick, LV_OPA_COVER, 0);
    }
}

void ui_AmPm_open(int hour, int minute, int marked, void (*next)(bool pm))
{
    if(ui_is_open(&ui_AmPmScreen)) return;
    s_hour = LV_CLAMP(1, hour, 12);
    s_minute = LV_CLAMP(0, minute, 59);
    s_marked = marked;
    s_next = next;
    ui_open(&ui_AmPmScreen);
}

const ui_screen_t ui_AmPmScreen = {
    .name = "AmPmScreen",
    .create = create,
};
