#pragma once

// Watches the buttons and publishes EVENT_BUTTON for each single, double and long press. A long press of BOOT also turns
// the screen off.
//
// Any press wakes a dimmed or dark screen as soon as the button goes down. That press does nothing else, so it has no
// event. The one after it counts again.
bool Input_Start();
