#pragma once
#include "lvgl.h"
typedef enum { FIX_GOOD, FIX_MOVED, FIX_COLOR, FIX_MISSING } fixture_variant_t;
lv_obj_t * fixture_create(fixture_variant_t variant);
