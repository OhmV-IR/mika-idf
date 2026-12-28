/**
 * @file ui_WifiRow.h
 * The Figma component WifiRow (58730:457): one network in the list of WifiListScreen, with its signal strength, a lock if
 * it has a password, what it is, and a bin if it is saved.
 *
 * A row is one object that draws itself, and the bin another, because a list has many and they share the 32 KB LVGL
 * heap.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char name[33];
    uint8_t level;   /* Signal strength from 0 to 3 */
    bool secured;    /* Needs a password */
    bool supported;  /* False if the device cannot join it */
    bool saved;
    bool connected;
    bool in_range;   /* False for a saved network that was not found */
} ui_wifi_network_t;

/* Adds an empty row to a list of ui_SettingsList.h. tapped gets LV_EVENT_CLICKED. */
lv_obj_t * ui_WifiRow_create(lv_obj_t * list, lv_event_cb_t tapped, void * user_data);

/* A row that is no network: "Use phone", to set up Wi-Fi from a phone. Figma: UsePhoneRow 58793:1168 */
lv_obj_t * ui_WifiRow_create_phone(lv_obj_t * list, lv_event_cb_t tapped);

/* Shows a network in a row, which may have shown another. network is kept, not copied: the row draws from it, so call
 * this again when it changes. forget gets LV_EVENT_CLICKED with user_data when the bin is
 * tapped, which takes touches in the last 56 x 56 px of the row. */
void ui_WifiRow_set(lv_obj_t * row, const ui_wifi_network_t * network, lv_event_cb_t forget, void * user_data);

#ifdef __cplusplus
}
#endif
