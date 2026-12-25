/**
 * @file ui_Cover.c
 */
#include "ui_Cover.h"
#include "../ui_theme.h"

#if LV_COLOR_DEPTH != 16 || LV_COLOR_16_SWAP != 0
    /* cppcheck does not find LVGL's headers, so it takes these for 0. The compiler checks them. */
    /* cppcheck-suppress preprocessorErrorDirective */
    #error "Covers are decoded as RGB565 that is not swapped"
#endif

typedef struct {
    lv_img_dsc_t image;  /* data is NULL for the placeholder */
} cover_t;

/* A rectangle of the placeholder, which is drawn on a grid of 64 by 64 */
static void draw_part(lv_draw_ctx_t * draw_ctx, const lv_area_t * box, lv_color_t color, int x1, int y1, int x2, int y2,
                      lv_coord_t radius)
{
    int width = lv_area_get_width(box);
    int height = lv_area_get_height(box);
    lv_area_t area = {
        .x1 = (lv_coord_t)(box->x1 + x1 * width / 64), .y1 = (lv_coord_t)(box->y1 + y1 * height / 64),
        .x2 = (lv_coord_t)(box->x1 + x2 * width / 64 - 1), .y2 = (lv_coord_t)(box->y1 + y2 * height / 64 - 1),
    };
    lv_draw_rect_dsc_t rect;
    lv_draw_rect_dsc_init(&rect);
    rect.bg_color = color;
    rect.radius = radius;
    lv_draw_rect(draw_ctx, &rect, &area);
}

/* Two notes with a beam. The colours are read here, so that a theme change shows */
static void draw_placeholder(lv_draw_ctx_t * draw_ctx, const lv_area_t * box)
{
    draw_part(draw_ctx, box, ui_colors.accent_soft, 0, 0, 64, 64, 0);
    draw_part(draw_ctx, box, ui_colors.accent, 24, 15, 50, 23, 0);                  /* The beam */
    draw_part(draw_ctx, box, ui_colors.accent, 24, 15, 28, 45, 0);                  /* Stems */
    draw_part(draw_ctx, box, ui_colors.accent, 46, 15, 50, 45, 0);
    draw_part(draw_ctx, box, ui_colors.accent, 14, 39, 28, 50, LV_RADIUS_CIRCLE);  /* Heads */
    draw_part(draw_ctx, box, ui_colors.accent, 36, 39, 50, 50, LV_RADIUS_CIRCLE);
}

static void cover_event(lv_event_t * e)
{
    cover_t * cover = lv_event_get_user_data(e);
    lv_event_code_t code = lv_event_get_code(e);
    if(code == LV_EVENT_DELETE) {
        lv_img_cache_invalidate_src(&cover->image);
        lv_mem_free(cover);
        return;
    }
    if(code != LV_EVENT_DRAW_MAIN) return;

    lv_draw_ctx_t * draw_ctx = lv_event_get_draw_ctx(e);
    lv_area_t box;
    lv_obj_get_coords(lv_event_get_target(e), &box);
    if(cover->image.data == NULL) {
        draw_placeholder(draw_ctx, &box);
        return;
    }

    const lv_area_t * old_clip = draw_ctx->clip_area;
    lv_area_t clip;
    if(!_lv_area_intersect(&clip, old_clip, &box)) return;
    lv_coord_t x = (lv_coord_t)(box.x1 + (lv_area_get_width(&box) - (lv_coord_t)cover->image.header.w) / 2);
    lv_coord_t y = (lv_coord_t)(box.y1 + (lv_area_get_height(&box) - (lv_coord_t)cover->image.header.h) / 2);
    lv_area_t area = {
        .x1 = x, .y1 = y,
        .x2 = (lv_coord_t)(x + cover->image.header.w - 1), .y2 = (lv_coord_t)(y + cover->image.header.h - 1),
    };
    lv_draw_img_dsc_t image;
    lv_draw_img_dsc_init(&image);
    draw_ctx->clip_area = &clip;
    lv_draw_img(draw_ctx, &image, &area, &cover->image);
    draw_ctx->clip_area = old_clip;
}

lv_obj_t * ui_Cover_create(lv_obj_t * parent, lv_coord_t size)
{
    lv_obj_t * obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(obj, size, size);

    cover_t * cover = lv_mem_alloc(sizeof(cover_t));
    LV_ASSERT_MALLOC(cover);
    lv_memset_00(cover, sizeof(cover_t));
    lv_obj_add_event_cb(obj, cover_event, LV_EVENT_ALL, cover);
    return obj;
}

void ui_Cover_set(lv_obj_t * cover_obj, const uint16_t * pixels, int size)
{
    cover_t * cover = lv_obj_get_event_user_data(cover_obj, cover_event);
    if(cover == NULL) return;
    if(cover->image.data == (const uint8_t *)pixels && (pixels == NULL || (int)cover->image.header.w == size)) return;

    lv_img_cache_invalidate_src(&cover->image);
    cover->image.header.cf = LV_IMG_CF_TRUE_COLOR;
    cover->image.header.w = (uint32_t)size;
    cover->image.header.h = (uint32_t)size;
    cover->image.data_size = (uint32_t)size * (uint32_t)size * sizeof(lv_color_t);
    cover->image.data = (const uint8_t *)pixels;
    lv_obj_invalidate(cover_obj);
}
