#pragma once
// Included by LVGL as LV_ASSERT_HANDLER_INCLUDE in the Spotify build: with
// LVGL on the system heap a failed allocation must reboot, not spin forever.
#include <stdlib.h>
#undef LV_ASSERT_HANDLER
#define LV_ASSERT_HANDLER abort();
