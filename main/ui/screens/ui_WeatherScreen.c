#include "../ui.h"

#include <string.h>

#define LOOK_MS         500
#define MOST_PLACE      144  /* Of the place's width. The screen is round, so a wider button would leave it */
#define PLACE_SIDES     56   /* What the button has beside the text */

typedef enum { VIEW_NONE, VIEW_READY, VIEW_LOADING, VIEW_NO_WIFI, VIEW_NO_PLACE, VIEW_NO_ANSWER } view_t;

/* Valid only while the screen is open */
static lv_obj_t * s_screen;
static lv_timer_t * s_timer;
static view_t s_view;
/* Only in VIEW_READY */
static lv_obj_t * s_button, * s_place, * s_icon, * s_temperature, * s_condition, * s_age, * s_speech;
static char s_shown_place[sizeof(((ui_weather_t *)0)->place)];

/* ---- Parts ---- */
static lv_obj_t * add_picture(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * picture = lv_img_create(s_screen);
    if(image) lv_img_set_src(picture, image);
    lv_obj_set_pos(picture, x, y);
    return picture;
}

static lv_obj_t * add_label(lv_style_t * style, bool black, lv_coord_t x, lv_coord_t y, lv_coord_t width)
{
    lv_obj_t * label = lv_label_create(s_screen);
    lv_obj_add_style(label, style, 0);
    if(black) lv_obj_add_style(label, &ui_style_text_black, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text_static(label, "");
    lv_obj_set_pos(label, x, y);
    lv_obj_set_width(label, width);
    return label;
}

/* Only what is new is drawn again, because this is called twice a second */
static void set_text(lv_obj_t * label, const char * text)
{
    if(strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

static void on_place(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_WeatherSettingsScreen);
}

static void add_place_button(void)
{
    /* Figma 58787:1088. As wide as the text makes it */
    s_button = lv_obj_create(s_screen);
    lv_obj_remove_style_all(s_button);
    lv_obj_clear_flag(s_button, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(s_button, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_button, ui_colors.accent_soft, 0);
    lv_obj_set_style_bg_color(s_button, ui_colors.accent_mid, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(s_button, LV_OPA_COVER, 0);
    lv_obj_set_height(s_button, 36);
    lv_obj_set_ext_click_area(s_button, 12);
    lv_obj_add_event_cb(s_button, on_place, LV_EVENT_CLICKED, NULL);
    UI_NAME(s_button, "PlaceButton");

    s_place = lv_label_create(s_button);
    lv_obj_add_style(s_place, &ui_style_text_key, 0);
    lv_label_set_long_mode(s_place, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s_place, 20, 6);
    lv_obj_set_height(s_place, ui_font_mogra_20.line_height);
    UI_NAME(s_place, "Place");

    lv_obj_t * chevron = lv_img_create(s_button);
    lv_img_set_src(chevron, &ui_img_chevron);
    lv_obj_set_style_img_recolor(chevron, ui_colors.text_blue, 0);
    lv_obj_set_style_img_recolor_opa(chevron, LV_OPA_COVER, 0);
    lv_obj_align(chevron, LV_ALIGN_TOP_RIGHT, -18, 9);
    UI_NAME(chevron, "Chevron");

    s_shown_place[0] = '\0';
}

static void show_place(const char * place)
{
    if(strcmp(place, s_shown_place) == 0) return;
    lv_snprintf(s_shown_place, sizeof(s_shown_place), "%s", place);
    const lv_coord_t text = lv_txt_get_width(place, (uint32_t)strlen(place), &ui_font_mogra_20, 0, LV_TEXT_FLAG_NONE);
    const lv_coord_t width = LV_MIN(text, MOST_PLACE);
    lv_label_set_text(s_place, place);
    lv_obj_set_width(s_place, width);
    lv_obj_set_width(s_button, (lv_coord_t)(width + PLACE_SIDES));
    lv_obj_align(s_button, LV_ALIGN_TOP_MID, 0, 20);
}

/* ---- The weather ---- */
static const lv_img_dsc_t * find_icon(ui_sky_t sky, bool night)
{
    switch(sky) {
        case UI_SKY_CLEAR:
            return night ? &ui_img_weather_clear_night : &ui_img_weather_clear_day;
        case UI_SKY_PARTLY_CLOUDY:
            return night ? &ui_img_weather_partly_night : &ui_img_weather_partly_day;
        case UI_SKY_FOG:
            return &ui_img_weather_fog;
        case UI_SKY_RAIN:
            return &ui_img_weather_rain;
        case UI_SKY_SNOW:
            return &ui_img_weather_snow;
        case UI_SKY_THUNDER:
            return &ui_img_weather_thunder;
        default:
            return &ui_img_weather_cloudy;
    }
}

/* What the mascot says. Two short lines fit */
static const char * find_words(const ui_weather_t * weather)
{
    if(weather->late) return weather->connected ? "I got no\nanswer. :(" : "I cannot\nlook. :(";
    if(weather->freezing) return "Brrr! Where\nis my scarf?";
    switch(weather->sky) {
        case UI_SKY_CLEAR:
            return weather->night ? "Look at all\nthe stars!" : "Let us go\noutside! :D";
        case UI_SKY_PARTLY_CLOUDY:
            return weather->night ? "I can see\nthe moon!" : "Hello,\nMr. Sun!";
        case UI_SKY_FOG:
            return "Where did it\nall go?";
        case UI_SKY_RAIN:
            return "Take an\numbrella!";
        case UI_SKY_SNOW:
            return "Let us build\na snowman!";
        case UI_SKY_THUNDER:
            return "That was\nloud! :O";
        default:
            return "Clouds are\nso fluffy!";
    }
}

static void describe_age(const ui_weather_t * weather, char * text, size_t size)
{
    const unsigned minutes = weather->age_minutes;
    const unsigned count = minutes < 60 ? minutes : minutes / 60;
    char age[32] = "Just now";
    if(minutes) lv_snprintf(age, sizeof(age), "%u %s%s ago", count, minutes < 60 ? "minute" : "hour", count == 1 ? "" : "s");
    if(weather->late && !weather->connected) lv_snprintf(text, size, "From %s, no Wi-Fi", age);
    else lv_snprintf(text, size, "%s", age);
}

static void add_weather(void)
{
    add_place_button();

    /* Figma 58787:1092 */
    s_icon = add_picture(NULL, 60, 60);
    UI_NAME(s_icon, "WeatherIcon");

    /* Figma 58787:1100 */
    s_temperature = add_label(&ui_style_text_title, false, 168, 74, 150);
    lv_obj_set_style_text_font(s_temperature, &ui_font_mogra_64, 0);
    UI_NAME(s_temperature, "Temperature");

    /* Figma 58787:1101 and 58787:1102 */
    s_condition = add_label(&ui_style_text_title, false, 40, 166, 280);
    UI_NAME(s_condition, "Condition");
    s_age = add_label(&ui_style_text_label, true, 40, 199, 280);
    UI_NAME(s_age, "Age");

    /* Figma 58787:1103 to 58787:1105 */
    lv_obj_t * bubble = add_picture(&ui_img_speech_bubble_mood, 88, 220);
    UI_NAME(bubble, "SpeechBubble");
    s_speech = add_label(&ui_style_text_label, true, 100, 238, 116);
    lv_obj_set_style_text_font(s_speech, &ui_font_mogra_15, 0);
    UI_NAME(s_speech, "SpeechText");
    lv_obj_t * mascot = add_picture(&ui_img_mascot_small, 218, 256);
    UI_NAME(mascot, "Mascot");

    /* Figma 58787:1106. The terms of the service ask for it, where its data is shown */
    lv_obj_t * credit = add_label(&ui_style_text_small, false, 60, 321, 240);
    lv_label_set_text_static(credit, "Weather data by Open-Meteo.com");
    UI_NAME(credit, "Credit");

    LV_UNUSED(bubble);
    LV_UNUSED(mascot);
}

static void show_weather(const ui_weather_t * weather)
{
    show_place(weather->place);
    const lv_img_dsc_t * icon = find_icon(weather->sky, weather->night);
    if(lv_img_get_src(s_icon) != icon) lv_img_set_src(s_icon, icon);

    char text[48];
    lv_snprintf(text, sizeof(text), "%d\xC2\xB0", weather->degrees);
    set_text(s_temperature, text);
    set_text(s_condition, weather->text);
    describe_age(weather, text, sizeof(text));
    set_text(s_age, text);
    set_text(s_speech, find_words(weather));
}

/* ---- Without a weather ---- */
static void on_join(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_WifiListScreen);
}

static void on_pick(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_WeatherPlaceScreen);
}

static void add_mascot(lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * mascot = add_picture(&ui_img_mascot4, x, y);
    UI_NAME(mascot, "Mascot");
    LV_UNUSED(mascot);
}

static void add_no_wifi(void)
{
    /* Figma 58787:1172. The symbol and the mark are those of RadioStationsScreen */
    add_mascot(72, 60);
    lv_obj_t * symbol = add_picture(&ui_img_wifi_large, 186, 62);
    lv_obj_t * mark = add_picture(&ui_img_cross, 252, 120);
    lv_obj_set_style_img_recolor(symbol, ui_colors.icon, 0);
    lv_obj_set_style_img_recolor(mark, ui_colors.error, 0);
    lv_obj_set_style_img_recolor_opa(symbol, LV_OPA_COVER, 0);
    lv_obj_set_style_img_recolor_opa(mark, LV_OPA_COVER, 0);
    UI_NAME(symbol, "WifiSymbol");
    UI_NAME(mark, "NoWifiMark");
    ui_add_message(s_screen, "The weather\nneeds Wi-Fi.", 174);
    ui_add_main_button(s_screen, "Join Wi-Fi", 248, on_join);
}

static void add_view(view_t view)
{
    if(view == VIEW_READY) {
        add_weather();
        return;
    }
    ui_SettingsTitle_create(s_screen, "Weather");
    if(view == VIEW_NO_WIFI) add_no_wifi();
    else if(view == VIEW_NO_PLACE) {
        /* Figma 58787:1185 */
        add_mascot(135, 50);
        ui_add_message(s_screen, "I cannot find\nout where\nwe are.", 156);
        ui_add_main_button(s_screen, "Pick a place", 252, on_pick);
    }
    else {
        /* Figma 58787:1167 and 58787:1192 */
        add_mascot(135, 68);
        ui_add_message(s_screen, view == VIEW_LOADING ? "Looking outside..."
                                                      : "I got no answer.\nI will try again\nin a minute.", 190);
    }
}

/* ---- What to show ---- */
static view_t find_view(ui_weather_state_t state)
{
    switch(state) {
        case UI_WEATHER_READY:
            return VIEW_READY;
        case UI_WEATHER_NO_WIFI:
            return VIEW_NO_WIFI;
        case UI_WEATHER_NO_PLACE:
            return VIEW_NO_PLACE;
        case UI_WEATHER_NO_ANSWER:
            return VIEW_NO_ANSWER;
        default:
            return VIEW_LOADING;
    }
}

static void look(lv_timer_t * timer)
{
    LV_UNUSED(timer);
    ui_weather_t weather;
    ui_event_weather_now(&weather);
    const view_t view = find_view(weather.state);
    if(view != s_view) {
        if(s_view != VIEW_NONE) ui_ignore_touch();  /* Or it would press what only just appeared under it */
        lv_obj_clean(s_screen);
        s_view = view;
        add_view(view);
    }
    if(view == VIEW_READY) show_weather(&weather);
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_screen = screen;
    s_view = VIEW_NONE;
    ui_event_weather_watch(true);
    look(NULL);
    s_timer = lv_timer_create(look, LOOK_MS, NULL);
}

static void destroy(void)
{
    lv_timer_del(s_timer);
    ui_event_weather_watch(false);
}

const ui_screen_t ui_WeatherScreen = {
    .name = "WeatherScreen",
    .create = create,
    .destroy = destroy,
};
