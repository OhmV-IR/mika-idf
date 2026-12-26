/**
 * What NowPlayingScreen shows, gathered from the player, the library and the covers. NowPlaying.cpp also carries out
 * what the screen's controls ask for. For the UI task only.
 */
#pragma once

// Fills in NowPlayingScreen. Call it after EVENT_PLAYER, EVENT_LIBRARY and EVENT_COVER, and when a screen opens. Does
// nothing while the screen is closed.
void NowPlaying_Show();
