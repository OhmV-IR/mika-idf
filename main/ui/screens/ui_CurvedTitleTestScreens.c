#include "ui_CurvedTitleTestScreens.h"

#include "../ui.h"

#if defined(UI_SIM) || CONFIG_UI_CURVED_TITLE_TEST

/* A screen that gets its real implementation can take its title from here */
static const struct {
    const char * layer;
    ui_curved_title_t title;
} TITLES[UI_CURVED_TITLE_TEST_COUNT] = {
    /* CoverFlowScreen, Figma 113:327 */
    { "ScreenTitle", { .text = "Cover flow", .style = &ui_style_text_body, .size = 22.5f,
                       .x = 97.875f, .y = 22.5f, .width = 174.375f, .height = 69.75f } },
    /* ToDoScreen, Figma 102:276 */
    { "ScreenTitle", { .text = "TO DO LIST", .style = &ui_style_text_label, .size = 16.875f,
                       .x = 95.625f, .y = 15.75f, .width = 168.75f, .height = 112.5f } },
    /* MoodIntroScreen, Figma 112:302 */
    { "QuestionLine1", { .text = "How is your", .style = &ui_style_text_title, .size = 28.125f,
                         .x = 87.75f, .y = 22.5f, .width = 184.5f, .height = 87.75f } },
    /* MoodPickerScreen, Figma 110:215 */
    { "QuestionLine1", { .text = "How is your", .style = &ui_style_text_title, .size = 28.125f,
                         .x = 86.625f, .y = 22.5f, .width = 184.5f, .height = 87.75f } },
    /* MessagesScreen, Figma 110:282 */
    { "ScreenTitle", { .text = "Messages", .style = &ui_style_text_title, .size = 28.125f,
                       .x = 97.875f, .y = 15.75f, .width = 164.25f, .height = 100.125f } },
    /* RelaxStartScreen, Figma 110:203 */
    { "StartText", { .text = "Tap to start", .style = &ui_style_text_title, .size = 28.125f,
                     .x = 77.625f, .y = 16.875f, .width = 196.875f, .height = 128.25f } },
};

static int current(void)
{
    int i = 0;
    while(i < UI_CURVED_TITLE_TEST_COUNT - 1 && !ui_is_open(&ui_CurvedTitleTestScreens[i])) i++;
    return i;
}

static void create(lv_obj_t * screen)
{
    const int i = current();
#if CONFIG_UI_CURVED_TITLE_TEST
    const uint32_t start = lv_tick_get();
#endif
    lv_obj_t * title = ui_CurvedTitle_create(screen, &TITLES[i].title);
    UI_NAME(title, TITLES[i].layer);
    LV_UNUSED(title);
#if CONFIG_UI_CURVED_TITLE_TEST
    lv_obj_t * info = lv_label_create(screen);
    lv_obj_add_style(info, &ui_style_text_label, 0);
    lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_fmt(info, "Title %d of %d\nDrawn in %u ms\nSwipe left or right", i + 1, UI_CURVED_TITLE_TEST_COUNT,
                          (unsigned)lv_tick_elaps(start));
    lv_obj_center(info);
#endif
}

static bool swipe(lv_dir_t direction)
{
    const int i = current();
    if(direction != LV_DIR_LEFT || i == UI_CURVED_TITLE_TEST_COUNT - 1) return false;
    ui_open(&ui_CurvedTitleTestScreens[i + 1]);
    return true;
}

const ui_screen_t ui_CurvedTitleTestScreens[UI_CURVED_TITLE_TEST_COUNT] = {
    { .name = "CurvedTitle:cover_flow", .create = create, .swipe = swipe },
    { .name = "CurvedTitle:to_do", .create = create, .swipe = swipe },
    { .name = "CurvedTitle:mood_intro", .create = create, .swipe = swipe },
    { .name = "CurvedTitle:mood_picker", .create = create, .swipe = swipe },
    { .name = "CurvedTitle:messages", .create = create, .swipe = swipe },
    { .name = "CurvedTitle:relax_start", .create = create, .swipe = swipe },
};

#endif
