// Hardware bring-up for the Waveshare ESP32-C6-Touch-AMOLED-2.16.
// Build and flash with: pio run -e hwtest -t upload
//
// Shows a test pattern with labeled corners, draws a dot where the screen is
// touched and logs touch, accelerometer and button events on the serial port.
// Send 0-3 over serial to change the display rotation.
#include <Arduino.h>

#include "BoardDisplay.h"
#include "OrientationSensor.h"
#include "PhysicalButtons.h"
#include "PowerManager.h"
#include "TouchController.h"

namespace {
PowerManager power;
BoardDisplay display;
TouchController touch;
OrientationSensor orientation;
PhysicalButtons buttons;
uint32_t next_accel_log_ms = 0;
bool touch_was_down = false;

void label(Arduino_GFX& gfx, int16_t x, int16_t y, const char* text,
           uint16_t color) {
  gfx.setTextSize(3);
  gfx.setTextColor(color, RGB565_BLACK);
  gfx.setCursor(x, y);
  gfx.print(text);
}

void drawPattern() {
  Arduino_GFX& gfx = display.gfx();
  const int16_t w = gfx.width();
  const int16_t h = gfx.height();
  gfx.fillScreen(RGB565_BLACK);
  constexpr int16_t box = 60;
  gfx.fillRect(0, 0, box, box, RGB565_RED);
  gfx.fillRect(w - box, 0, box, box, RGB565_GREEN);
  gfx.fillRect(0, h - box, box, box, RGB565_BLUE);
  gfx.fillRect(w - box, h - box, box, box, RGB565_YELLOW);
  gfx.drawRect(0, 0, w, h, RGB565_WHITE);
  label(gfx, box + 8, 18, "TL red", RGB565_RED);
  label(gfx, w - box - 8 - 18 * 8, 18, "TR green", RGB565_GREEN);
  label(gfx, box + 8, h - 42, "BL blue", RGB565_BLUE);
  label(gfx, w - box - 8 - 18 * 9, h - 42, "BR yellow", RGB565_YELLOW);
  gfx.drawFastHLine(w / 2 - 30, h / 2, 60, RGB565_WHITE);
  gfx.drawFastVLine(w / 2, h / 2 - 30, 60, RGB565_WHITE);
  gfx.setTextSize(2);
  gfx.setTextColor(RGB565_WHITE, RGB565_BLACK);
  gfx.setCursor(w / 2 - 90, h / 2 + 50);
  gfx.printf("rotation %u", display.rotation());
  gfx.setCursor(w / 2 - 90, h / 2 + 80);
  gfx.print("hwtest C6 2.16");
}
}  // namespace

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("hwtest: start");

  const bool pmu_ok = power.begin();
  Serial.printf("hwtest: AXP2101 %s\n", pmu_ok ? "ready" : "NOT FOUND");
  if (!display.begin(power)) {
    Serial.println("hwtest: display init FAILED");
  }
  display.setBrightness(200);
  drawPattern();

  Serial.printf("hwtest: touch %s\n", touch.begin() ? "ready" : "NOT FOUND");
  Serial.printf("hwtest: QMI8658 %s\n",
                orientation.begin() ? "ready" : "NOT FOUND");
  buttons.begin();
  Serial.printf("hwtest: PWR key via PMU %s\n",
                buttons.pmuAvailable() ? "ready" : "NOT FOUND");
  Serial.printf("hwtest: free heap %u, largest block %u\n", ESP.getFreeHeap(),
                heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
}

void loop() {
  while (Serial.available()) {
    const int c = Serial.read();
    if (c >= '0' && c <= '3') {
      const uint8_t rotation = static_cast<uint8_t>(c - '0');
      display.setRotation(rotation);
      touch.setRotation(rotation);
      drawPattern();
      Serial.printf("hwtest: rotation %u\n", rotation);
    }
  }

  int16_t raw_x = 0;
  int16_t raw_y = 0;
  const bool down = touch.readRaw(raw_x, raw_y);
  if (down) {
    TouchPoint point;
    if (touch.read(point)) {
      display.gfx().fillCircle(point.x, point.y, 6, RGB565_WHITE);
      if (!touch_was_down) {
        Serial.printf("hwtest: touch raw=(%d,%d) mapped=(%d,%d)\n", raw_x,
                      raw_y, point.x, point.y);
      }
    }
  }
  touch_was_down = down;

  PhysicalButton button;
  if (buttons.poll(button)) {
    const char* name = button == PhysicalButton::kBoot   ? "BOOT (GPIO9)"
                       : button == PhysicalButton::kUser ? "KEY (GPIO10)"
                                                         : "PWR (AXP2101)";
    Serial.printf("hwtest: %lu ms button %s\n", millis(), name);
  }

  if (static_cast<int32_t>(millis() - next_accel_log_ms) >= 0) {
    next_accel_log_ms = millis() + 1000;
    float x = 0, y = 0, z = 0;
    if (orientation.readAcceleration(x, y, z)) {
      Serial.printf("hwtest: accel x=%.2f y=%.2f z=%.2f\n", x, y, z);
    }
  }
  delay(15);
}
