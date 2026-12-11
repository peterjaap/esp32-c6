#pragma once

// Two swipeable pages: Clawdmeter's meters (the screen ui_init() builds) and
// the Spotify page. Without CLAWD_SPOTIFY these are no-ops, so shared code
// can call them unconditionally.

#include <stdint.h>

#ifdef CLAWD_SPOTIFY
// Hang diagnosis: loop() marks each step; a monitor task reports a step
// that takes over two seconds.
extern volatile const char* g_loop_stage;
extern volatile uint32_t g_loop_stage_ms;
extern volatile const char* g_spotify_stage;
#define LOOP_STAGE(name) (g_loop_stage = (name), g_loop_stage_ms = millis())
void pages_init(int width, int height);
// Filters every touch sample (after the wake filter) before LVGL sees it:
// a new touch is held back until it is clearly a tap or a hold, a swipe is
// hidden and switches pages. Returns true when LVGL's press must be reset.
bool pages_touch(bool* pressed, uint16_t* x, uint16_t* y);
void pages_tick(void);
// Back to the meters, e.g. when Clawd raises an alert.
void pages_show_meters(void);
// Serial `page`: switch pages without a swipe (testing).
void pages_toggle(void);
#else
#define LOOP_STAGE(name) ((void)0)
inline void pages_init(int, int) {}
inline bool pages_touch(bool*, uint16_t*, uint16_t*) { return false; }
inline void pages_tick(void) {}
inline void pages_show_meters(void) {}
inline void pages_toggle(void) {}
#endif
