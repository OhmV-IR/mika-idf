/**
 * @file ui_licences.h
 * The licence notices of the fonts, icons and libraries in the firmware. make_licences.py writes ui_licences.c.
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char * name;
    const char * text;  /* Lines end only where a paragraph does. Less than 64 KB */
} ui_licence_t;

extern const ui_licence_t ui_licences[];
extern const int ui_licence_count;

#ifdef __cplusplus
}
#endif
