#pragma once

#include <Arduino.h>

struct TouchPoint {
  int16_t x = 0;
  int16_t y = 0;
};

// CST9220 capacitive touch (CST92xx register layout) on the shared I2C bus.
// PowerManager::begin() must have started Wire first.
class TouchController {
 public:
  bool begin();
  bool read(TouchPoint& point);
  // Raw controller coordinates, before any mapping. For bring-up only.
  bool readRaw(int16_t& raw_x, int16_t& raw_y);
  void setRotation(uint8_t rotation) { rotation_ = rotation & 3; }

 private:
  uint8_t rotation_ = 3;
};
