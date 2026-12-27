/**
 * @file ui_bench.h
 * Finds widgets by the name of their Figma layer, so that main/impl/Bench.cpp can touch them. Only with CONFIG_BENCH.
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What UI_NAME does in this build. The name must stay in memory */
void ui_bench_name(lv_obj_t * obj, const char * name);

/* For ui_screen.c: the screen with this root is about to be deleted */
void ui_bench_forget(const lv_obj_t * root);

/* NULL if no open screen has it. If several do, the one that opened last */
lv_obj_t * ui_bench_find(const char * name);

/* The screen, overlay, message and ringing screen that are open. NULL if there is none. In ui_screen.c */
void ui_bench_open(const char * names[4]);

#ifdef __cplusplus
}
#endif
