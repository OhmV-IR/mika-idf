#include "../ui.h"

#define REACTION_MS  2500  /* How long the mascot reacts before the chart opens */
#define FADED        LV_OPA_30
#define TOUCH_AROUND 20    /* Around a face, almost up to the next one */

#define FACES 3

/* From left to right. A fill is as large in Figma as its face without the outline, which covers its edge */
static const struct {
    ui_mood_t mood;
    lv_coord_t x;             /* Of the face */
    const lv_img_dsc_t * face, * large_face;
    const char * word;        /* In "You said ... today" */
    const char * reaction;
    const char * fill_layer, * face_layer;
} MOODS[FACES] = {
    {UI_MOOD_SAD, 57, &ui_img_mood_sad_54, &ui_img_mood_sad_78, "sad", "Oh no. Here\nis a hug. :(", "SadFill", "SadFace"},
    {UI_MOOD_NEUTRAL, 153, &ui_img_mood_neutral_54, &ui_img_mood_neutral_78, "okay", "Okay is\nokay. :)", "NeutralFill", "NeutralFace"},
    {UI_MOOD_HAPPY, 249, &ui_img_mood_happy_54, &ui_img_mood_happy_78, "happy", "Yay! I am\nhappy too. :D", "HappyFill", "HappyFace"},
};

/* Valid only while the screen is open */
static lv_obj_t * s_screen;
static struct {
    lv_obj_t * fill;
    lv_obj_t * face;  /* The outline, eyes and mouth */
} s_faces[FACES];
static lv_obj_t * s_ring;     /* Around the mood that today has. NULL if it has none */
static lv_obj_t * s_message;  /* The same */
static bool s_date_known;
static lv_timer_t * s_reacting;  /* Runs once a face was tapped, until the chart opens */

static lv_obj_t * add_text(lv_obj_t * parent, lv_style_t * style, const char * text,
                           lv_coord_t x, lv_coord_t y, lv_coord_t width, lv_coord_t height)
{
    lv_obj_t * label = lv_label_create(parent);
    lv_obj_add_style(label, style, 0);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, text);
    lv_obj_set_pos(label, x, y);
    lv_obj_set_size(label, width, height);
    return label;
}

static lv_obj_t * add_picture(const lv_img_dsc_t * image, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t * picture = lv_img_create(s_screen);
    lv_img_set_src(picture, image);
    lv_obj_set_pos(picture, x, y);
    return picture;
}

static lv_obj_t * add_circle(lv_color_t color)
{
    lv_obj_t * circle = lv_obj_create(s_screen);
    lv_obj_remove_style_all(circle);
    lv_obj_clear_flag(circle, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_radius(circle, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(circle, color, 0);
    lv_obj_set_style_bg_opa(circle, LV_OPA_COVER, 0);
    return circle;
}

static void place(lv_obj_t * obj, lv_coord_t x, lv_coord_t y, lv_coord_t size)
{
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, size, size);
}

/* Shows which mood today has */
static void mark(ui_mood_t mood)
{
    if(s_ring) {
        lv_obj_del(s_ring);
        lv_obj_del(s_message);
        s_ring = s_message = NULL;
    }
    for(int i = 0; i < FACES; i++) {
        if(MOODS[i].mood != mood) continue;

        /* Figma 58773:946 */
        s_ring = add_circle(ui_colors.accent_soft);
        lv_obj_set_style_border_width(s_ring, 4, 0);
        lv_obj_set_style_border_color(s_ring, ui_colors.text_blue, 0);
        place(s_ring, (lv_coord_t)(MOODS[i].x - 10), 128, 74);
        lv_obj_move_background(s_ring);  /* Behind the face */
        UI_NAME(s_ring, "ChosenRing");

        /* Figma 58773:956 */
        s_message = add_text(s_screen, &ui_style_text_body, "", 40, 222, 280, 81);
        lv_label_set_text_fmt(s_message, "You said %s today.\nTap another face\nto change it.", MOODS[i].word);
        UI_NAME(s_message, "Message");
    }
}

/* ---- After a tap on a face ---- */
static void go_on(void)
{
    ui_open(&ui_MoodChartScreen);
    /* The check-in is over, so the chart goes back to where that was opened */
    ui_forget(&ui_MoodPickerScreen);
    ui_forget(&ui_MoodIntroScreen);
    ui_forget(&ui_MoodAskedScreen);
}

static void on_reacted(lv_timer_t * timer)
{
    if(ui_has_overlay()) {  /* Such as quick settings, which opening a screen would close */
        lv_timer_set_period(timer, 200);
        return;
    }
    ui_ignore_touch();
    go_on();
}

static void react(int chosen)
{
    for(int i = 0; i < FACES; i++) {
        if(i == chosen) continue;
        lv_obj_set_style_bg_opa(s_faces[i].fill, FADED, 0);
        lv_obj_set_style_img_opa(s_faces[i].face, FADED, 0);
    }
    lv_img_set_src(s_faces[chosen].face, MOODS[chosen].large_face);
    lv_obj_set_pos(s_faces[chosen].face, (lv_coord_t)(MOODS[chosen].x - 12), 126);
    place(s_faces[chosen].fill, (lv_coord_t)(MOODS[chosen].x - 9), 129, 72);
    mark(UI_MOOD_NONE);

    /* Figma 58773:907, 58773:908 and 58773:909, and the same in the other two */
    lv_obj_t * bubble = add_picture(&ui_img_speech_bubble_mood, 120, 212);
    UI_NAME(bubble, "SpeechBubble");
    lv_obj_t * speech = add_text(s_screen, &ui_style_text_label, MOODS[chosen].reaction, 128, 230, 124, 40);
    lv_obj_add_style(speech, &ui_style_text_black, 0);
    UI_NAME(speech, "SpeechText");
    lv_obj_t * mascot = add_picture(&ui_img_mascot_small, 246, 266);
    UI_NAME(mascot, "Mascot");
    LV_UNUSED(bubble);
    LV_UNUSED(mascot);

    s_reacting = lv_timer_create(on_reacted, REACTION_MS, NULL);
}

static void on_face(lv_event_t * e)
{
    int chosen = 0;
    while(chosen < FACES - 1 && s_faces[chosen].face != lv_event_get_current_target(e)) chosen++;
    if(!s_reacting && ui_event_mood_choose(MOODS[chosen].mood)) react(chosen);
}

/* ---- The faces ---- */
static void add_faces(void)
{
    /* Figma 110:215 */
    lv_obj_t * question = ui_CurvedTitle_create(s_screen, &(ui_curved_title_t){
        .text = "How is your", .style = &ui_style_text_title, .size = 28.125f,
        .x = 86.625f, .y = 22.5f, .width = 184.5f, .height = 87.75f,
    });
    UI_NAME(question, "QuestionLine1");
    LV_UNUSED(question);

    /* Figma 110:216 */
    lv_obj_t * going = add_text(s_screen, &ui_style_text_title, "day going", 82, 53, 195, 57);
    UI_NAME(going, "QuestionLine2");
    LV_UNUSED(going);

    /* Figma 110:271, 110:253, 110:273, 110:238, 110:275 and 123:272 */
    const lv_color_t colors[FACES] = {ui_colors.mood_sad, ui_colors.mood_neutral, ui_colors.mood_happy};
    for(int i = 0; i < FACES; i++) {
        lv_obj_t * fill = add_circle(colors[i]);
        place(fill, (lv_coord_t)(MOODS[i].x + 2), 140, 50);
        UI_NAME(fill, MOODS[i].fill_layer);
        s_faces[i].fill = fill;

        lv_obj_t * face = add_picture(MOODS[i].face, MOODS[i].x, 138);
        lv_obj_set_style_img_recolor(face, ui_colors.icon, 0);
        lv_obj_set_style_img_recolor_opa(face, LV_OPA_COVER, 0);
        lv_obj_add_flag(face, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(face, TOUCH_AROUND);
        lv_obj_add_event_cb(face, on_face, LV_EVENT_CLICKED, NULL);
        UI_NAME(face, MOODS[i].face_layer);
        s_faces[i].face = face;
    }
    s_ring = s_message = NULL;
}

/* ---- While the date is unknown ---- */
static void on_clock_settings(lv_event_t * e)
{
    LV_UNUSED(e);
    ui_open(&ui_ClockSettingsScreen);
}

static void add_no_date(void)
{
    /* Figma 58773:959, 58773:960 and 58773:961 */
    lv_obj_t * title = add_text(s_screen, &ui_style_text_title, "Mood", 60, 15, 240, 34);
    UI_NAME(title, "Title");
    lv_obj_t * time = add_text(s_screen, &ui_style_text_digits, "--:--", 60, 62, 240, 48);
    UI_NAME(time, "ClockTime");
    lv_obj_t * message = add_text(s_screen, &ui_style_text_body,
                                  "I do not know what\nday it is yet, so I\ncannot save a mood.", 40, 126, 280, 81);
    UI_NAME(message, "Message");

    /* Figma 58773:962 and 58773:963 */
    lv_obj_t * button = add_circle(ui_colors.text_blue);
    lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(button, 90, 232);
    lv_obj_set_size(button, 180, 48);
    lv_obj_set_style_bg_color(button, ui_colors.accent, LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, on_clock_settings, LV_EVENT_CLICKED, NULL);
    UI_NAME(button, "MainButton");
    lv_obj_t * label = add_text(button, &ui_style_text_key, "Clock settings", 0, 12, 180, 24);
    lv_obj_set_style_text_color(label, ui_colors.background, 0);
    UI_NAME(label, "MainLabel");

    /* Figma 58773:964 */
    lv_obj_t * mascot = add_picture(&ui_img_mascot_tiny, 160, 296);
    UI_NAME(mascot, "Mascot");

    LV_UNUSED(title);
    LV_UNUSED(time);
    LV_UNUSED(message);
    LV_UNUSED(mascot);
}

/* ---- The screen ---- */
void ui_MoodPickerScreen_set_today(bool date_known, ui_mood_t mood)
{
    /* A new choice comes back here while the mascot reacts to it */
    if(!ui_is_open(&ui_MoodPickerScreen) || s_reacting) return;
    if(date_known != s_date_known) {
        s_date_known = date_known;
        lv_obj_clean(s_screen);
        if(date_known) add_faces();
        else add_no_date();
    }
    if(date_known) mark(mood);
}

static void create(lv_obj_t * screen)
{
    UI_NAME(screen, "Background");
    s_screen = screen;
    s_reacting = NULL;
    s_date_known = true;  /* ui_event_opened() says if it is, and which mood today has */
    add_faces();
}

static void destroy(void)
{
    if(s_reacting) lv_timer_del(s_reacting);
    s_reacting = NULL;
}

/* While the mascot reacts there is nothing to go back to, because the question is answered */
static bool swipe(lv_dir_t direction)
{
    if(!s_reacting || (direction != LV_DIR_LEFT && direction != LV_DIR_RIGHT)) return false;
    go_on();
    return true;
}

const ui_screen_t ui_MoodPickerScreen = {
    .name = "MoodPickerScreen",
    .create = create,
    .destroy = destroy,
    .swipe = swipe,
};
