#pragma once

#include <Arduino.h>

// AXP2101 power-management IC. It supplies the display (ALDO3), the touch
// controller and the sensors, so it must be configured before any of them.
class PowerManager {
 public:
  // Starts the shared I2C bus and sets the board's 3.3 V rails.
  bool begin();

  // Power-cycles the display supply. The CO5300 has no reset GPIO on this
  // board, so this is its hardware reset.
  void resetDisplay();

  bool available() const { return available_; }

 private:
  bool available_ = false;
};
