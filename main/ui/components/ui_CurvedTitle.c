#include "ui_CurvedTitle.h"

#include <math.h>
#include <stdlib.h>

#include "ui_comp.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

/* Turning letters makes them blurry. Larger ones that are turned and made smaller at the same time stay sharp. */
LV_FONT_DECLARE(ui_font_mogra_56);
#define FONT           (&ui_font_mogra_56)
#define FONT_SIZE      56.25f
#define BASELINE       0.363f  /* How far the baseline is inside the ellipse, measured in the Figma design. Times the font size */
#define STEP           4.0f    /* px. How precisely to measure along the path */

typedef struct {
    lv_obj_t obj;
    const char * text;
    lv_img_dsc_t drawing;      /* How much of the text's colour each pixel has. No data: draw the text straight */
    lv_area_t place;           /* Of the drawing or the straight text, from the object's top left corner */
} curved_title_t;

typedef struct {
    uint32_t code;
    lv_font_glyph_dsc_t glyph;
    float x, y;                /* The left end of its baseline, from the object's top left corner */
    float sin, cos;            /* How far it is turned */
} letter_t;

static void on_delete(const lv_obj_class_t * class_p, lv_obj_t * obj);
static void on_event(const lv_obj_class_t * class_p, lv_event_t * e);

static const lv_obj_class_t CLASS = {
    .base_class = &lv_obj_class,
    .destructor_cb = on_delete,
    .event_cb = on_event,
    .instance_size = sizeof(curved_title_t),
};

#ifdef UI_SIM
bool ui_CurvedTitle_no_memory;
int ui_CurvedTitle_drawings;
#endif

/* ---- Memory ---- */
static uint8_t * allocate(size_t size)
{
#ifdef ESP_PLATFORM
    return heap_caps_calloc(1, size, MALLOC_CAP_SPIRAM);  /* malloc would use internal memory for a block this small */
#else
    if(ui_CurvedTitle_no_memory) return NULL;
    uint8_t * memory = calloc(1, size);
    if(memory) ui_CurvedTitle_drawings++;
    return memory;
#endif
}

static void on_delete(const lv_obj_class_t * class_p, lv_obj_t * obj)
{
    LV_UNUSED(class_p);
    const curved_title_t * self = (const curved_title_t *)obj;
    if(!self->drawing.data) return;
    lv_img_cache_invalidate_src(&self->drawing);
    free((void *)self->drawing.data);
#ifdef UI_SIM
    ui_CurvedTitle_drawings--;
#endif
}

/* ---- Placing the letters ---- */

/* The first letter that the font lacks, or 0 */
static uint32_t missing_letter(const char * text)
{
    uint32_t i = 0, letter;
    while((letter = _lv_txt_encoded_next(text, &i)) != 0) {
        lv_font_glyph_dsc_t glyph;
        if(!lv_font_get_glyph_dsc(FONT, &glyph, letter, 0) || glyph.is_placeholder) return letter;
    }
    return 0;
}

static float text_length(const ui_curved_title_t * title)
{
    int32_t length = 0;
    uint32_t i = 0, letter;
    while((letter = _lv_txt_encoded_next(title->text, &i)) != 0) {
        length += lv_font_get_glyph_width(FONT, letter, _lv_txt_encoded_next(&title->text[i], NULL));
    }
    return (float)length * title->size / FONT_SIZE;
}

/* Where on the ellipse a point is, as an angle, when it is this far along from the top */
static float find_angle(float radius_x, float radius_y, float distance)
{
    const int steps = (int)(fabsf(distance) / STEP) + 1;
    const float step = distance / (float)steps;
    float angle = 0;
    for(int i = 0; i < steps; i++) {
        const float middle = angle + step / 2 / hypotf(radius_x * cosf(angle), radius_y * sinf(angle));
        angle += step / hypotf(radius_x * cosf(middle), radius_y * sinf(middle));
    }
    return angle;
}

/* Finds the next letter of the text and its place. False at the end. index and distance say where the last one ended */
static bool next_letter(const ui_curved_title_t * title, uint32_t * index, float * distance, letter_t * letter)
{
    letter->code = _lv_txt_encoded_next(title->text, index);
    if(letter->code == 0) return false;
    lv_font_get_glyph_dsc(FONT, &letter->glyph, letter->code, _lv_txt_encoded_next(&title->text[*index], NULL));

    const float half = (float)letter->glyph.adv_w * title->size / FONT_SIZE / 2;
    const float radius_x = title->width / 2, radius_y = title->height / 2;
    const float angle = find_angle(radius_x, radius_y, *distance + half);
    *distance += 2 * half;

    const float along_x = radius_x * cosf(angle), along_y = radius_y * sinf(angle);
    letter->cos = along_x / hypotf(along_x, along_y);
    letter->sin = along_y / hypotf(along_x, along_y);

    /* From the path to the middle of the baseline, and then to its left end */
    const float inside = BASELINE * title->size;
    letter->x = title->x - roundf(title->x) + radius_x + radius_x * sinf(angle) - inside * letter->sin - half * letter->cos;
    letter->y = title->y - roundf(title->y) + radius_y - radius_y * cosf(angle) + inside * letter->cos - half * letter->sin;
    return true;
}

/* The pixels that the letter touches */
static lv_area_t letter_area(const letter_t * letter, float scale)
{
    const float left = (float)letter->glyph.ofs_x * scale, right = left + (float)letter->glyph.box_w * scale;
    const float bottom = -(float)letter->glyph.ofs_y * scale, top = bottom - (float)letter->glyph.box_h * scale;
    const float c = letter->cos, s = letter->sin;
    return (lv_area_t){
        .x1 = (lv_coord_t)floorf(letter->x + fminf(left * c, right * c) - fmaxf(top * s, bottom * s)),
        .y1 = (lv_coord_t)floorf(letter->y + fminf(left * s, right * s) + fminf(top * c, bottom * c)),
        .x2 = (lv_coord_t)ceilf(letter->x + fmaxf(left * c, right * c) - fminf(top * s, bottom * s)),
        .y2 = (lv_coord_t)ceilf(letter->y + fmaxf(left * s, right * s) + fmaxf(top * c, bottom * c)),
    };
}

/* ---- Drawing ---- */

/* Adds a letter to the drawing. Each pixel becomes the average of several points in the large letter. */
static void draw_letter(uint8_t * drawing, const lv_area_t * place, const letter_t * letter, float scale)
{
    const uint8_t * bitmap = lv_font_get_glyph_bitmap(FONT, letter->code);  /* 4 bits per pixel */
    const int box_w = letter->glyph.box_w, box_h = letter->glyph.box_h;
    if(!bitmap || box_w == 0) return;

    /* Positions in the large letter are in 1/65536 pixel. A step right on the screen is a step (right, -down) in it */
    const int points = LV_MAX((int)(1.5f / scale), 1);
    const float step = 65536 / scale / (float)points;
    const int32_t right = (int32_t)(letter->cos * step), down = (int32_t)(letter->sin * step);
    const float first = 0.5f / (float)points;

    const lv_area_t area = letter_area(letter, scale);
    const int width = lv_area_get_width(place);
    for(int y = area.y1; y <= area.y2; y++) {
        for(int x = area.x1; x <= area.x2; x++) {
            const float dx = (float)x + first - letter->x, dy = (float)y + first - letter->y;
            int32_t row_u = (int32_t)(((dx * letter->cos + dy * letter->sin) / scale - (float)letter->glyph.ofs_x) * 65536);
            int32_t row_v = (int32_t)(((dy * letter->cos - dx * letter->sin) / scale + (float)(letter->glyph.ofs_y + box_h)) * 65536);
            int sum = 0;
            for(int i = 0; i < points; i++, row_u += down, row_v += right) {
                int32_t u = row_u, v = row_v;
                for(int j = 0; j < points; j++, u += right, v -= down) {
                    if(u < 0 || v < 0 || u >= box_w << 16 || v >= box_h << 16) continue;
                    const int at = (v >> 16) * box_w + (u >> 16);
                    sum += at & 1 ? bitmap[at >> 1] & 0xF : bitmap[at >> 1] >> 4;
                }
            }
            uint8_t * pixel = &drawing[(y - place->y1) * width + x - place->x1];
            *pixel = (uint8_t)LV_MIN(*pixel + sum * 17 / (points * points), 255);
        }
    }
}

/* False if there is no memory for it, or nothing to draw */
static bool draw_curved(curved_title_t * self, const ui_curved_title_t * title)
{
    const float scale = title->size / FONT_SIZE, start = -text_length(title) / 2;
    letter_t letter;

    bool first = true;
    uint32_t index = 0;
    for(float distance = start; next_letter(title, &index, &distance, &letter); first = false) {
        const lv_area_t area = letter_area(&letter, scale);
        if(first) self->place = area;
        else _lv_area_join(&self->place, &self->place, &area);
    }
    if(first) return false;

    const lv_coord_t width = lv_area_get_width(&self->place), height = lv_area_get_height(&self->place);
    uint8_t * drawing = allocate((size_t)width * (size_t)height);
    if(!drawing) return false;
    index = 0;
    for(float distance = start; next_letter(title, &index, &distance, &letter);) {
        draw_letter(drawing, &self->place, &letter, scale);
    }
    self->drawing.header.cf = LV_IMG_CF_ALPHA_8BIT;
    self->drawing.header.w = (uint32_t)width;
    self->drawing.header.h = (uint32_t)height;
    self->drawing.data_size = (uint32_t)width * (uint32_t)height;
    self->drawing.data = drawing;
    return true;
}

/* At the top of the Figma layer, in the middle. The round edge can hide a little of the ends of a long title */
static void place_straight(curved_title_t * self, const ui_curved_title_t * title)
{
    lv_obj_t * obj = &self->obj;
    lv_point_t size;
    lv_txt_get_size(&size, self->text, lv_obj_get_style_text_font(obj, LV_PART_MAIN), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const lv_coord_t x = (lv_coord_t)((title->width - (float)size.x) / 2);
    lv_area_set(&self->place, x, 0, (lv_coord_t)(x + size.x - 1), (lv_coord_t)(size.y - 1));
}

static void draw(const curved_title_t * self, lv_draw_ctx_t * ctx)
{
    lv_area_t area = self->place;
    lv_area_move(&area, self->obj.coords.x1, self->obj.coords.y1);

    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    lv_obj_init_draw_label_dsc((lv_obj_t *)&self->obj, LV_PART_MAIN, &label);
    if(!self->drawing.data) {
        lv_draw_label(ctx, &label, &area, self->text, NULL);
        return;
    }
    lv_draw_img_dsc_t image;
    lv_draw_img_dsc_init(&image);
    image.recolor = label.color;
    image.recolor_opa = LV_OPA_COVER;
    image.opa = label.opa;
    lv_draw_img(ctx, &image, &area, &self->drawing);
}

static void on_event(const lv_obj_class_t * class_p, lv_event_t * e)
{
    LV_UNUSED(class_p);
    if(lv_obj_event_base(&CLASS, e) != LV_RES_OK) return;
    const curved_title_t * self = (const curved_title_t *)lv_event_get_target(e);
    const lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_DRAW_MAIN) {
        draw(self, lv_event_get_draw_ctx(e));
    }
    else if(code == LV_EVENT_REFR_EXT_DRAW_SIZE) {
        /* The letters are partly outside the Figma layer */
        const lv_coord_t beside = (lv_coord_t)LV_MAX(-self->place.x1, self->place.x2 - lv_obj_get_width(&self->obj) + 1);
        const lv_coord_t above = (lv_coord_t)LV_MAX(-self->place.y1, self->place.y2 - lv_obj_get_height(&self->obj) + 1);
        lv_event_set_ext_draw_size(e, LV_MAX(beside, above));
    }
}

lv_obj_t * ui_CurvedTitle_create(lv_obj_t * parent, const ui_curved_title_t * title)
{
    lv_obj_t * obj = lv_obj_class_create_obj(&CLASS, parent);
    lv_obj_class_init_obj(obj);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_style(obj, title->style, LV_PART_MAIN);
    lv_obj_set_pos(obj, (lv_coord_t)roundf(title->x), (lv_coord_t)roundf(title->y));
    lv_obj_set_size(obj, (lv_coord_t)roundf(title->width), (lv_coord_t)roundf(title->height));

    curved_title_t * self = (curved_title_t *)obj;
    self->text = title->text;
    const uint32_t missing = missing_letter(title->text);
    if(missing) {
        UI_ERROR("The curved title \"%s\" has a letter that its font lacks: U+%04X. Add the title to CURVED_TITLES in "
                 "main/ui/fonts/make_fonts.py, then run: python main/ui/fonts/make_fonts.py 56",
                 title->text, (unsigned)missing);
    }
    if(missing || !draw_curved(self, title)) place_straight(self, title);
    lv_obj_update_layout(obj);
    lv_obj_refresh_ext_draw_size(obj);
    return obj;
}
