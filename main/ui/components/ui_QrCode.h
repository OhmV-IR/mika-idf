/**
 * @file ui_QrCode.h
 * A QR code on a white card, as UploadScreen and PhoneSetupScreen have it. The card has a border as Figma draws it, which
 * a camera needs.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A card in the middle of the parent, size pixels wide, for a code of modules pixels. Its place in Figma is rounded down.
 * Returns the code, which is empty, inside the card */
lv_obj_t * ui_QrCode_create(lv_obj_t * parent, lv_coord_t y, lv_coord_t size, lv_coord_t modules);

/* 25 x 25 modules hold up to 26 letters, and 29 x 29 up to 42. modules above must be a whole number of pixels for each */
void ui_QrCode_set(lv_obj_t * code, const char * text);

#ifdef __cplusplus
}
#endif
