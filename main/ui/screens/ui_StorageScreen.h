#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    UI_CARD_READY,
    UI_CARD_NONE,
    UI_CARD_UNREADABLE,  /* Not FAT32, or damaged */
    UI_CARD_UNKNOWN,     /* A fault on our side */
} ui_card_t;

typedef struct {
    ui_card_t card;
    uint32_t card_used_kb, card_free_kb;          /* Only if it is ready */
    bool internal_ready;
    uint32_t internal_used_kb, internal_free_kb;  /* Only if it is ready */
} ui_storage_t;

/* The settings page that shows how full the SD card and the internal storage are. While it is open, it asks again every
 * 2 seconds with ui_event_measure_storage, because the card can be taken out. */
void ui_StorageScreen_set(const ui_storage_t * storage);

extern const ui_screen_t ui_StorageScreen;

#ifdef __cplusplus
}
#endif
