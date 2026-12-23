#include "ui.h"

#include <string.h>

/* Every screen, so that it can be opened by name and tested. */
static const ui_screen_t * const SCREENS[] = {
    &ui_WelcomeScreen,
    &ui_ClockScreen,
    &ui_QuickSettingsScreen,
};
#define SCREEN_COUNT (sizeof(SCREENS) / sizeof(SCREENS[0]))

void ui_init(void)
{
    ui_theme_init();
    ui_screen_init(&ui_QuickSettingsScreen);
    ui_open_now(&ui_WelcomeScreen);
}

bool ui_show_screen(const char * name)
{
    for(size_t i = 0; i < SCREEN_COUNT; i++) {
        if(strcmp(SCREENS[i]->name, name) == 0) {
            ui_open_now(SCREENS[i]);
            return true;
        }
    }
    return false;
}

#if defined(UI_SIM) || CONFIG_UI_SCREENSHOT
static uint32_t heap_free(void)
{
    lv_mem_monitor_t heap;
    lv_mem_monitor(&heap);
    return heap.free_size;
}

int32_t ui_test_open_close(int times, void (*wait)(uint32_t ms))
{
    const uint32_t slide_ms = 400;  /* Longer than a slide */
    uint32_t before = 0;
    for(int i = 0; i <= times; i++) {
        for(size_t s = 0; s < SCREEN_COUNT; s++) {
            /* Whichever screen is open, this closes it and opens another */
            ui_open(SCREENS[s]);
            wait(slide_ms);
        }
        ui_open(SCREENS[0]);  /* Closes the overlay too */
        wait(slide_ms);
        if(i == 0) before = heap_free();  /* The first round may allocate things that are kept */
    }
    return (int32_t)(before - heap_free());
}
#endif
