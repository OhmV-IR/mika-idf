#include "ui_relax.h"

#include "ui.h"
#include "ui_relax_logic.h"

#define TICK_MS 20

/* The activities, in the order of a session */
static const ui_screen_t * const ACTIVITIES[] = {
#if CONFIG_MIKA_RELAX_BREATHE
    &ui_RelaxBreatheScreen,
#endif
#if CONFIG_MIKA_RELAX_SPIRAL
    &ui_RelaxSpiralScreen,
#endif
#if CONFIG_MIKA_RELAX_FIVE_THINGS
    &ui_RelaxFiveThingsScreen,
#endif
#if CONFIG_MIKA_RELAX_COLOURS
    &ui_RelaxColorsScreen,
#endif
#if CONFIG_MIKA_RELAX_NUMBERS
    &ui_RelaxNumbersScreen,
#endif
#if CONFIG_MIKA_RELAX_SQUIGGLE
    &ui_RelaxSquiggleScreen,
#endif
    NULL,  /* So that it also compiles without any. A session then only has its end */
};
#define ACTIVITY_COUNT ((int)(sizeof(ACTIVITIES) / sizeof(ACTIVITIES[0])) - 1)

static const ui_screen_t * const * s_activities = ACTIVITIES;
static int s_count = ACTIVITY_COUNT;

#ifdef UI_SIM
void ui_Relax_set_activities(const ui_screen_t * const * activities, int count)
{
    s_activities = activities ? activities : ACTIVITIES;
    s_count = activities ? count : ACTIVITY_COUNT;
}
#endif

/* The activity that is open. Valid only while screen is not NULL */
static struct {
    lv_obj_t * screen;
    lv_obj_t * cover;     /* On top of everything outside the active phase, so that touches reach nothing else */
    lv_obj_t * controls;  /* NULL outside the active phase */
    ui_relax_activity_t activity;
    ui_relax_logic_t logic;
    lv_timer_t * timer;
    uint32_t ticked;      /* When the timer last ran */
} s_open;

static bool s_dark;  /* The display is off */

static void open_activity(int index)
{
    ui_replace(index == UI_RELAX_END ? &ui_RelaxEndScreen : s_activities[index]);
}

void ui_Relax_start(void)
{
    open_activity(ui_relax_after(-1, s_count));
}

bool ui_Relax_is_running(void)
{
    return s_open.screen && ui_relax_logic_is_running(&s_open.logic);
}

bool ui_Relax_is_open(void)
{
    return s_open.screen != NULL;
}

void ui_Relax_set_dark(bool dark)
{
    s_dark = dark;
}

/* ---- What the user does. on_tick carries it out ---- */
static void on_tap(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_relax_logic_tap(&s_open.logic);
}

static void on_leave(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_relax_logic_leave(&s_open.logic);
}

static void on_skip(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_relax_logic_skip(&s_open.logic);
}

/* ---- The phases ---- */
static void begin_active_phase(void)
{
    if(s_open.activity.instruction) lv_obj_add_flag(s_open.activity.instruction, LV_OBJ_FLAG_HIDDEN);
    /* A finger that is still on it stays with it until it is lifted, because of LV_OBJ_FLAG_PRESS_LOCK */
    lv_obj_add_flag(s_open.cover, LV_OBJ_FLAG_HIDDEN);
    if(s_open.activity.start) s_open.activity.start();
    s_open.controls = ui_RelaxControls_create(s_open.screen, on_leave, on_skip);
    lv_obj_fade_in(s_open.controls, UI_RELAX_FADE_MS, 0);
}

void ui_Relax_finish(bool reaction)
{
    if(!s_open.screen || !ui_relax_logic_finish(&s_open.logic, reaction) || !reaction) return;
    if(s_open.controls) lv_obj_del(s_open.controls);
    s_open.controls = NULL;
    lv_obj_clear_flag(s_open.cover, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_open.cover);
    ui_ignore_touch();  /* The cover only stops new touches */
}

static void on_tick(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    const uint32_t passed = lv_tick_elaps(s_open.ticked);
    s_open.ticked = lv_tick_get();

    /* Overlays, messages and the screensaver are on the top layer. While a screen slides or fades in, another is active */
    const bool hidden = s_dark || lv_obj_get_child_cnt(lv_layer_top()) > 0 || lv_scr_act() != s_open.screen;
    const bool touched = lv_disp_get_inactive_time(NULL) <= passed;
    switch(ui_relax_logic_pass(&s_open.logic, passed, hidden, touched)) {
        case UI_RELAX_STAY:
            if(!hidden && s_open.logic.phase == UI_RELAX_ACTIVE && s_open.activity.tick) s_open.activity.tick(passed);
            break;
        case UI_RELAX_FADE:
            if(s_open.activity.instruction) lv_obj_fade_out(s_open.activity.instruction, UI_RELAX_FADE_MS, 0);
            break;
        case UI_RELAX_BEGIN:
            begin_active_phase();
            break;
        case UI_RELAX_NEXT:
            open_activity(s_open.logic.next);  /* The screen of this activity is gone now */
            break;
        case UI_RELAX_LEAVE:
            ui_back();  /* And here */
            break;
    }
}

/* However the screen closes, also by a swipe or the button of the device */
static void on_delete(lv_event_t * e)
{
    LV_UNUSED(e);
    lv_timer_del(s_open.timer);
    s_open.screen = NULL;
}

void ui_Relax_begin(lv_obj_t * screen, const ui_relax_activity_t * activity)
{
    int index = 0;
    while(index < s_count && !ui_is_open(s_activities[index])) index++;

    s_open.screen = screen;
    s_open.controls = NULL;
    s_open.activity = *activity;
    ui_relax_logic_open(&s_open.logic, index, s_count, activity->instruction != NULL, activity->waits);
    lv_obj_add_event_cb(screen, on_delete, LV_EVENT_DELETE, NULL);

    s_open.cover = lv_obj_create(screen);
    lv_obj_remove_style_all(s_open.cover);
    lv_obj_clear_flag(s_open.cover, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_open.cover, LV_HOR_RES, LV_VER_RES);
    lv_obj_add_event_cb(s_open.cover, on_tap, LV_EVENT_CLICKED, NULL);

    s_open.ticked = lv_tick_get();
    s_open.timer = lv_timer_create(on_tick, TICK_MS, NULL);
}
