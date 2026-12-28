/**
 * @file ui_CalendarScreen.h
 * The next event of the calendar. Figma frames 58799:1179 (event), 58799:1204 (long-name), 58799:1229 (now), 58799:1255
 * (all-day), 58799:1280 (old), 58799:1306 (nothing-today), 58799:1331 (not-set-up), 58799:1338 (no-wifi), 58799:1351
 * (bad-link), 58799:1428 (loading) and 58799:1433 (no-answer).
 *
 * It asks ui_event_calendar_now twice a second while it is open. "Add link" opens UploadScreen, because the link of the
 * calendar is entered on the upload page.
 */
#pragma once

#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ui_screen_t ui_CalendarScreen;

#ifdef __cplusplus
}
#endif
