#include "ui_bench.h"

#if CONFIG_BENCH
#include <string.h>

#define MOST_NAMES 200

typedef struct {
    lv_obj_t * obj;
    const lv_obj_t * root;  /* Of its screen */
    const char * name;
} named_t;

static named_t s_named[MOST_NAMES];
static int s_count;

static const lv_obj_t * root_of(const lv_obj_t * obj)
{
    const lv_obj_t * parent;
    while((parent = lv_obj_get_parent(obj)) != NULL && parent != lv_layer_top()) obj = parent;
    return obj;
}

void ui_bench_name(lv_obj_t * obj, const char * name)
{
    const lv_obj_t * const root = root_of(obj);
    /* A screen that makes its widgets again takes the places of the old ones, or the names would run out */
    int i = 0;
    while(i < s_count && i < MOST_NAMES && !(s_named[i].root == root && strcmp(s_named[i].name, name) == 0)) i++;
    if(i == MOST_NAMES) {
        LV_LOG_WARN("Too many names");
        return;
    }
    s_named[i] = (named_t) {obj, root, name};
    if(i == s_count) s_count++;
}

void ui_bench_forget(const lv_obj_t * root)
{
    int kept = 0;
    for(int i = 0; i < s_count; i++) {
        if(s_named[i].root != root) s_named[kept++] = s_named[i];
    }
    s_count = kept;
}

lv_obj_t * ui_bench_find(const char * name)
{
    for(int i = s_count - 1; i >= 0; i--) {
        /* A screen may have deleted the widget before it closes */
        if(strcmp(s_named[i].name, name) == 0 && lv_obj_is_valid(s_named[i].obj)) return s_named[i].obj;
    }
    return NULL;
}
#endif
