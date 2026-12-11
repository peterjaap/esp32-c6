#pragma once

#ifdef CLAWD_SPOTIFY

#include <lvgl.h>

// The Spotify page: an LVGL screen beside Clawdmeter's meters. pages.cpp
// owns which screen is shown; this file builds and refreshes the Spotify one.
lv_obj_t* spotify_page_create(int width, int height);

// Applies the latest service state. Call from loop() (LVGL thread only).
void spotify_page_tick(bool visible);

#endif  // CLAWD_SPOTIFY
