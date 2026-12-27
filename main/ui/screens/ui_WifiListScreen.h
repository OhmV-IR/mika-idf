/**
 * @file ui_WifiListScreen.h
 * The Wi-Fi networks, to join one or forget a saved one, and a way to choose and type on a phone instead. Figma frames
 * 58730:458 (scanning), 58790:1118 (list) and 58730:531 (empty).
 *
 * It asks for a scan when it opens and every 10 seconds, see ui_events.h. While a finger is on the screen, what it shows
 * stays as it is, so that nothing appears under the finger. The rows also wait while the list scrolls. Both catch up
 * afterwards.
 */
#pragma once

#include <stdbool.h>

#include "../components/ui_WifiRow.h"
#include "../ui_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The networks that were found and all saved ones, in the order to show them. They are copied. scanning is true while
 * looking for more. Does nothing while the screen is closed.
 * There is room for 20 rows. With more networks, the last ones are left out, but no saved or connected one. */
void ui_WifiListScreen_set(const ui_wifi_network_t * networks, int count, bool scanning);

extern const ui_screen_t ui_WifiListScreen;

#ifdef __cplusplus
}
#endif
