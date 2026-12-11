#ifdef CLAWD_SPOTIFY

#include "pages.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_attr.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lvgl.h>
#include <stdlib.h>

#include "spotify_page.h"

namespace {
constexpr int kSwipeMinPx = 90;      // horizontal travel that counts
constexpr int kSwipeSlopPx = 30;     // movement before we claim the touch
constexpr uint32_t kAnimMs = 220;

lv_obj_t* meters = nullptr;
lv_obj_t* spotify = nullptr;
bool on_spotify = false;

constexpr uint32_t kDecideMs = 120;  // a still finger this long is a press

enum class Touch : uint8_t { kIdle, kPending, kPassing, kSwiping };
Touch touch = Touch::kIdle;
bool emit_release = false;  // a quick tap was passed as a press: release next
uint32_t start_ms = 0;
int16_t start_x = 0;
int16_t start_y = 0;
int16_t last_x = 0;  // the controller's coordinates are stale after release
int16_t last_y = 0;

void show(bool to_spotify) {
  if (to_spotify == on_spotify || meters == nullptr || spotify == nullptr) return;
  on_spotify = to_spotify;
  // The screensaver face lives on the top layer, above every screen.
  if (to_spotify) lv_obj_add_flag(lv_layer_top(), LV_OBJ_FLAG_HIDDEN);
  else lv_obj_remove_flag(lv_layer_top(), LV_OBJ_FLAG_HIDDEN);
  // Meters on the left, Spotify on the right: swipe left to reach Spotify.
  lv_screen_load_anim(to_spotify ? spotify : meters,
                      to_spotify ? LV_SCR_LOAD_ANIM_MOVE_LEFT : LV_SCR_LOAD_ANIM_MOVE_RIGHT,
                      kAnimMs, 0, false);
  Serial.printf("pages: %s\n", to_spotify ? "spotify" : "meters");
}
}  // namespace

// Survive the watchdog reset, so the next boot can say where loop() hung.
RTC_NOINIT_ATTR volatile const char* g_loop_stage;
RTC_NOINIT_ATTR volatile uint32_t g_loop_stage_ms;
RTC_NOINIT_ATTR volatile const char* g_spotify_stage;
RTC_NOINIT_ATTR uint32_t g_hang_words[40];  // loopTask's saved context + stack
RTC_NOINIT_ATTR uint32_t g_hang_state;

extern TaskHandle_t loopTaskHandle;  // Arduino's main.cpp

// Called by ESP-IDF in the task watchdog ISR before it panics: keep the
// loop task's saved registers (word 0 is its PC, word 1 its RA) and the
// code addresses on its stack, for the next boot to print.
extern "C" void esp_task_wdt_isr_user_handler(void) {
  if (loopTaskHandle == nullptr) return;
  const uint32_t* top = *(const uint32_t* const*)loopTaskHandle;  // pxTopOfStack
  g_hang_state = (uint32_t)eTaskGetState(loopTaskHandle) |
                 ((uint32_t)uxTaskPriorityGet(loopTaskHandle) << 8);
  int n = 0;
  g_hang_words[n++] = top[0];
  g_hang_words[n++] = top[1];
  for (int i = 2; i < 600 && n < 40; ++i) {
    const uint32_t w = top[i];
    if ((w >= 0x42000000 && w < 0x42800000) || (w >= 0x40800000 && w < 0x40880000 && (w & 1) == 0 && w < 0x40830000)) {
      g_hang_words[n++] = w;
    }
  }
  while (n < 40) g_hang_words[n++] = 0;
}

void pages_init(int width, int height) {
  meters = lv_screen_active();
  spotify = spotify_page_create(width, height);
  if (esp_reset_reason() == ESP_RST_TASK_WDT) {
    Serial.printf("HANG REPORT: loop() was in %s, spotify task in %s, state %u prio %u\nHANG PCS:",
                  (const char*)g_loop_stage, (const char*)g_spotify_stage,
                  (unsigned)(g_hang_state & 0xFF), (unsigned)(g_hang_state >> 8));
    for (int i = 0; i < 40 && g_hang_words[i]; ++i) Serial.printf(" 0x%08x", (unsigned)g_hang_words[i]);
    Serial.println();
  }
  g_spotify_stage = "start";
  Serial.printf("pages: loop priority %u\n", (unsigned)uxTaskPriorityGet(nullptr));
  const esp_task_wdt_config_t wdt = {10000, 0, true};
  esp_task_wdt_reconfigure(&wdt);
  esp_task_wdt_add(nullptr);
  Serial.printf("pages: heap free %u, largest %u after UI\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}

bool pages_touch(bool* pressed, uint16_t* x, uint16_t* y) {
  const bool raw = *pressed;
  if (raw) {
    last_x = *x;
    last_y = *y;
  }
  if (emit_release) {  // second half of a quick tap
    emit_release = false;
    *pressed = false;
    if (!raw) touch = Touch::kIdle;
    return false;
  }
  const int dx = (int)last_x - start_x;
  const int dy = (int)last_y - start_y;
  const bool horizontal = abs(dx) > kSwipeSlopPx && abs(dx) > 2 * abs(dy);
  bool reset = false;

  if (raw) {
    switch (touch) {
      case Touch::kIdle:
        touch = Touch::kPending;
        start_ms = millis();
        start_x = last_x;
        start_y = last_y;
        *pressed = false;
        break;
      case Touch::kPending:
        if (horizontal) {
          touch = Touch::kSwiping;
          *pressed = false;
        } else if (millis() - start_ms >= kDecideMs || abs(dy) > kSwipeSlopPx) {
          touch = Touch::kPassing;  // a hold or a vertical drag: LVGL's
        } else {
          *pressed = false;
        }
        break;
      case Touch::kPassing:
        if (horizontal) {  // a slow start that turned into a swipe
          touch = Touch::kSwiping;
          *pressed = false;
          reset = true;
        }
        break;
      case Touch::kSwiping:
        *pressed = false;
        break;
    }
    return reset;
  }

  switch (touch) {
    case Touch::kPending:  // a quick tap: press now, release next sample
      *pressed = true;
      *x = start_x;
      *y = start_y;
      emit_release = true;
      break;
    case Touch::kSwiping:
      if (abs(dx) >= kSwipeMinPx) show(dx < 0);
      touch = Touch::kIdle;
      break;
    default:
      touch = Touch::kIdle;
      break;
  }
  return false;
}

void pages_tick(void) {
  esp_task_wdt_reset();
  spotify_page_tick(on_spotify);
}

void pages_show_meters(void) { show(false); }

void pages_toggle(void) { show(!on_spotify); }

#endif  // CLAWD_SPOTIFY
