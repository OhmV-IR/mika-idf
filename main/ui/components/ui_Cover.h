/**
 * @file ui_Cover.h
 * The cover of a song or playlist, and the placeholder for one without a picture: a note on a pale square.
 *
 *   lv_obj_t * cover = ui_Cover_create(screen, 64);
 *   lv_obj_set_pos(cover, 143, 55);
 *   ui_Cover_set(cover, pixels, 64);  // When there is a picture
 *
 * The pictures come from main/include/CoverService.h, which shows how to get them.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A square that shows the placeholder. */
lv_obj_t * ui_Cover_create(lv_obj_t * parent, lv_coord_t size);

/* Shows a picture of size * size pixels in RGB565, or the placeholder for NULL. The pixels are not copied, so they must
 * stay until the next call or until the object is deleted. A picture of another size than the object is centred on it,
 * and cut off where it is larger. */
void ui_Cover_set(lv_obj_t * cover, const uint16_t * pixels, int size);

#ifdef __cplusplus
}
#endif
