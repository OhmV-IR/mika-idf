/**
 * Renders one UI scenario without a window.
 *   ui_sim --list
 *   ui_sim --screen NAME --state NAME --out DIR [--settle MS] [--serial]
 * Writes DIR/frame.ppm and DIR/tree.json. With --serial it also writes
 * DIR/serial.txt, the same text the device sends for a screenshot.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui_sim.h"
#include "ScreenCapture.h"

#define W 360
#define H 360
#define TICK_MS 10
#define MAX_NAMES 512

/* Same draw buffer size as LVGL_Driver.h */
static lv_color_t buf1[W * H / 10], buf2[W * H / 10];
static lv_color_t frame[W * H];
static FILE * serial_out;

void ui_sim_assert(const char * file, int line)
{
    fprintf(stderr, "LVGL assert at %s:%d (often: the %d KB LVGL heap is full)\n",
            file, line, (int)(LV_MEM_SIZE / 1024));
    exit(3);
}

void ui_sim_error(const char * format, ...)
{
    va_list args;
    va_start(args, format);
    fputs("error: ", stderr);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
    exit(3);
}

/* ---- UI_NAME registry ---- */
static struct { const lv_obj_t * obj; const char * name; } names[MAX_NAMES];
static int name_count;

static void forget_name(lv_event_t * e)
{
    const lv_obj_t * obj = lv_event_get_target(e);
    for(int i = 0; i < name_count; i++) if(names[i].obj == obj) names[i].obj = NULL;
}

void ui_sim_name(lv_obj_t * obj, const char * name)
{
    if(name_count == MAX_NAMES) {
        fprintf(stderr, "Too many UI_NAME calls (max %d)\n", MAX_NAMES);
        exit(3);
    }
    names[name_count].obj = obj;
    names[name_count++].name = name;
    lv_obj_add_event_cb(obj, forget_name, LV_EVENT_DELETE, NULL);
}

static const char * name_of(const lv_obj_t * obj)
{
    for(int i = name_count - 1; i >= 0; i--) if(names[i].obj == obj) return names[i].name;
    return NULL;
}

/* ---- display ---- */
static void serial_line(const char * line, void * ctx)
{
    (void)ctx;
    fputs(line, serial_out);
}

static void flush(lv_disp_drv_t * drv, const lv_area_t * a, lv_color_t * px)
{
    int w = lv_area_get_width(a);
    if(serial_out) ScreenCapture_Tile(a->x1, a->y1, w, lv_area_get_height(a), (const uint16_t *)px, serial_line, NULL);
    for(int y = a->y1; y <= a->y2; y++, px += w) memcpy(&frame[y * W + a->x1], px, w * sizeof(*px));
    lv_disp_flush_ready(drv);
}

/* ---- output ---- */
static void json_str(FILE * f, const char * s)
{
    fputc('"', f);
    for(; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if(c == '"' || c == '\\') fprintf(f, "\\%c", c);
        else if(c < 0x20) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static unsigned hex(lv_color_t c) { return lv_color_to32(c) & 0xFFFFFF; }

static void dump(FILE * f, lv_obj_t * obj, bool hidden, bool * first)
{
    hidden = hidden || lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN);
    const char * name = name_of(obj);
    fprintf(f, "%s\n  {\"name\": ", *first ? "" : ",");
    *first = false;
    if(name) json_str(f, name); else fputs("null", f);
    fprintf(f, ", \"box\": [%d, %d, %d, %d], \"hidden\": %s", obj->coords.x1, obj->coords.y1,
            lv_obj_get_width(obj), lv_obj_get_height(obj), hidden ? "true" : "false");
    fprintf(f, ", \"bg\": \"#%06X\", \"bg_opa\": %d", hex(lv_obj_get_style_bg_color(obj, 0)),
            lv_obj_get_style_bg_opa(obj, 0));
    if(lv_obj_check_type(obj, &lv_label_class)) {
        fputs(", \"text\": ", f);
        json_str(f, lv_label_get_text(obj));
        fprintf(f, ", \"text_color\": \"#%06X\", \"line_height\": %d", hex(lv_obj_get_style_text_color(obj, 0)),
                lv_font_get_line_height(lv_obj_get_style_text_font(obj, 0)));
    }
    fputc('}', f);
    for(uint32_t i = 0; i < lv_obj_get_child_cnt(obj); i++) dump(f, lv_obj_get_child(obj, i), hidden, first);
}

static FILE * open_out(const char * dir, const char * file)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, file);
    FILE * f = fopen(path, "wb");
    if(!f) {
        fprintf(stderr, "Cannot write %s\n", path);
        exit(2);
    }
    return f;
}

static void run(int ms)
{
    for(int t = 0; t < ms; t += TICK_MS) {
        lv_tick_inc(TICK_MS);
        lv_timer_handler();
    }
}

int main(int argc, char ** argv)
{
    const char * screen = NULL, * state = "default", * out = NULL;
    int settle = 1000;
    bool serial = false;
    for(int i = 1; i < argc; i++) {
        bool more = i + 1 < argc;
        if(!strcmp(argv[i], "--list")) {
            for(const ui_scenario_t * s = ui_scenarios; s->screen; s++) printf("%s:%s\n", s->screen, s->state);
            return 0;
        }
        else if(!strcmp(argv[i], "--serial")) serial = true;
        else if(!strcmp(argv[i], "--screen") && more) screen = argv[++i];
        else if(!strcmp(argv[i], "--state") && more) state = argv[++i];
        else if(!strcmp(argv[i], "--out") && more) out = argv[++i];
        else if(!strcmp(argv[i], "--settle") && more) settle = atoi(argv[++i]);
        else {
            fprintf(stderr, "Bad argument: %s\n", argv[i]);
            return 2;
        }
    }
    const ui_scenario_t * s = ui_scenarios;
    while(screen && s->screen && (strcmp(s->screen, screen) || strcmp(s->state, state))) s++;
    if(!screen || !out || !s->screen) {
        fprintf(stderr, "No scenario %s:%s (see --list)\n", screen ? screen : "?", state);
        return 2;
    }

    lv_init();
    static lv_disp_draw_buf_t draw_buf;
    static lv_disp_drv_t drv;
    lv_disp_draw_buf_init(&draw_buf, buf1, buf2, W * H / 10);
    lv_disp_drv_init(&drv);
    drv.hor_res = W;
    drv.ver_res = H;
    drv.flush_cb = flush;
    drv.draw_buf = &draw_buf;
    lv_disp_drv_register(&drv);

    lv_obj_t * scr = s->open();
    if(!scr) {
        fprintf(stderr, "Scenario %s:%s returned no screen\n", screen, state);
        return 3;
    }
    lv_scr_load(scr);
    run(settle);

    if(serial) {
        serial_out = open_out(out, "serial.txt");
        ScreenCapture_Begin(W, H, serial_line, NULL);
        lv_obj_invalidate(lv_scr_act());
        lv_refr_now(NULL);
        ScreenCapture_End(serial_line, NULL);
        fclose(serial_out);
        serial_out = NULL;
    }

    FILE * f = open_out(out, "frame.ppm");
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for(int i = 0; i < W * H; i++) {
        unsigned c = hex(frame[i]);
        fputc(c >> 16, f);
        fputc(c >> 8, f);
        fputc(c, f);
    }
    fclose(f);

    lv_mem_monitor_t mem;
    lv_mem_monitor(&mem);
    f = open_out(out, "tree.json");
    fprintf(f, "{\"heap_peak\": %u, \"heap_size\": %u, \"objects\": [", (unsigned)mem.max_used, (unsigned)mem.total_size);
    bool first = true;
    dump(f, lv_scr_act(), false, &first);
    dump(f, lv_layer_top(), false, &first);
    fputs("\n]}\n", f);
    fclose(f);
    return 0;
}
