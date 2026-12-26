// Stands in for main/ui/ui_events.h, without LVGL, in system_tests.cpp and cover_flow_tests.cpp
#pragma once
#include <cstdint>

void ui_event_set_brightness(int percent);
void ui_event_set_dim_after(int seconds);
void ui_event_set_off_after(int seconds);
void ui_event_set_volume_limit(int percent);
void ui_event_set_bass(int decibels);
void ui_event_set_mid(int decibels);
void ui_event_set_treble(int decibels);
void ui_event_reset_tone(void);
void ui_event_play_playlist(uint32_t playlist);
void ui_event_measure_storage(void);
void ui_event_factory_reset(void);
void ui_event_todo_add(const char* text);
void ui_event_todo_edit(uint32_t id, const char* text);
void ui_event_todo_tick(uint32_t id, bool ticked);
void ui_event_todo_full(void);

#define UI_ALBUM_COVER_SLOTS 8
int ui_event_albums(void);
uint32_t ui_event_album_id(int album);
const char* ui_event_album_name(int album);
const char* ui_event_album_song(int album);
int ui_event_album_playing(void);
const uint16_t* ui_event_album_cover(int album, int slot, int size);
void ui_event_album_play(int album);
void ui_event_albums_closed(void);
void ui_event_wifi_cancel(void);
bool ui_event_wifi_retry(void);
void ui_event_wifi_scan(void);
void ui_event_wifi_join(const char* name, const char* password);
bool ui_event_wifi_join_saved(const char* name);
