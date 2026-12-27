/**
 * What NowPlayingScreen shows, gathered from the player, the library, the covers and the radio. It shows whichever of
 * music and radio played last. NowPlaying.cpp also carries out what the screen's controls ask for. For the UI task only.
 */
#pragma once

// Fills in NowPlayingScreen. Call it after EVENT_PLAYER, EVENT_LIBRARY, EVENT_COVER and EVENT_RADIO, and when a screen
// opens. While the screen is closed, it only remembers whether music or radio played last.
void NowPlaying_Show();
