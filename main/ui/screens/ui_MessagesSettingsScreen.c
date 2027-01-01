/* Figma 58774:1055. Also the page for only one of the two, messages and moods, in firmware without the other */
#include "../ui.h"

#if CONFIG_MIKA_MESSAGES
/* What the page shows. The values until the settings are known are those of the frame */
static bool s_messages = true, s_24_hour;
static int s_bedtime = 20 * 60 + 30;  /* Minutes since midnight */

/* Valid only while the screen is open */
static lv_obj_t * s_messages_row, * s_bedtime_row;

/* ---- Choosing the bedtime ----
 * The pickers are screens of their own, so what is chosen so far is kept here */
static int s_hour, s_minute;  /* The hour is from 0 to 23 */

static void finish(void)
{
    ui_event_set_bedtime(s_hour * 60 + s_minute);
    ui_open(&ui_MessagesSettingsScreen);  /* Closes every step */
}

static void on_am_pm(bool pm)
{
    s_hour = s_hour % 12 + (pm ? 12 : 0);
    finish();
}

/* hour is from 1 to 12, or from 0 to 23 with the 24-hour display */
static void on_time(int hour, int minute)
{
    s_minute = minute;
    if(s_24_hour) {
        s_hour = hour;
        finish();
        return;
    }
    const bool pm = s_hour >= 12;
    s_hour = hour % 12 + (pm ? 12 : 0);  /* Kept for if the user goes back */
    ui_AmPm_open(hour, minute, pm, on_am_pm);
}

static void on_bedtime(lv_event_t * e)
{
    LV_UNUSED(e);
    s_hour = s_bedtime / 60;
    s_minute = s_bedtime % 60;
    ui_AlarmHourScreen_set_24_hour(s_24_hour);
    ui_AlarmTime_open(s_24_hour ? s_hour : (s_hour % 12 ? s_hour % 12 : 12), s_minute, on_time);
}

/* The switch changes once the page is told about the new setting */
static void on_messages(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_set_messages(!s_messages);
}

static void show(void)
{
    const int hour = s_bedtime / 60, minute = s_bedtime % 60;
    char text[16];
    if(s_24_hour) lv_snprintf(text, sizeof(text), "%d:%02d", hour, minute);
    else lv_snprintf(text, sizeof(text), "%d:%02d %s", hour % 12 ? hour % 12 : 12, minute, hour < 12 ? "AM" : "PM");
    ui_SettingsRow_set_value(s_bedtime_row, text);
    ui_SettingsRow_set_on(s_messages_row, s_messages);
}
#endif

#if CONFIG_MIKA_MOOD
static bool s_ask_mood = true;
static lv_obj_t * s_mood_row;  /* Valid only while the screen is open */

/* As on_messages */
static void on_mood(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_set_ask_mood(!s_ask_mood);
}

static void on_clear_moods(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_event_clear_moods();
}
#endif

static void create(lv_obj_t * screen)
{
#if CONFIG_MIKA_MESSAGES
    lv_obj_t * list = ui_SettingsList_create(screen, "Messages");
#else
    lv_obj_t * list = ui_SettingsList_create(screen, "Mood");
#endif
#ifdef UI_SIM
    UI_NAME(list, NULL);  /* This frame has no layer for the list, unlike those of the other pages */
#endif
#if CONFIG_MIKA_MESSAGES
    s_messages_row = ui_SettingsList_add_switch(list, NULL, "Messages", on_messages, NULL);
    UI_NAME(s_messages_row, "MessagesRow");
#endif
#if CONFIG_MIKA_MOOD
    s_mood_row = ui_SettingsList_add_switch(list, NULL, "Ask my mood", on_mood, NULL);
    UI_NAME(s_mood_row, "MoodRow");
    ui_SettingsRow_set_on(s_mood_row, s_ask_mood);
#endif
#if CONFIG_MIKA_MESSAGES
    s_bedtime_row = ui_SettingsList_add_open(list, NULL, "Bedtime", "", on_bedtime, NULL);
    UI_NAME(s_bedtime_row, "BedtimeRow");
    show();
#endif
#if CONFIG_MIKA_MOOD
    lv_obj_t * clear_moods = ui_SettingsList_add_open(list, NULL, "Clear moods", NULL, on_clear_moods, NULL);
    UI_NAME(clear_moods, "ClearMoodsRow");
    LV_UNUSED(clear_moods);
#endif
}

#if CONFIG_MIKA_MESSAGES
void ui_MessagesSettingsScreen_set(bool messages, int bedtime, bool hour_24)
{
    s_messages = messages;
    s_bedtime = bedtime;
    s_24_hour = hour_24;
    if(ui_is_open(&ui_MessagesSettingsScreen)) show();
}
#endif

#if CONFIG_MIKA_MOOD
void ui_MessagesSettingsScreen_set_ask_mood(bool ask_mood)
{
    s_ask_mood = ask_mood;
    if(ui_is_open(&ui_MessagesSettingsScreen)) ui_SettingsRow_set_on(s_mood_row, s_ask_mood);
}
#endif

const ui_screen_t ui_MessagesSettingsScreen = {
    .name = "MessagesSettingsScreen",
    .create = create,
};
