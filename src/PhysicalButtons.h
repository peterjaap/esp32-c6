#pragma once

#include <Arduino.h>

enum class PhysicalButton {
  kNone,
  kBoot,   // GPIO9
  kUser,   // KEY, GPIO10
  kPower,  // PWR, via AXP2101 PWRON
};

class PhysicalButtons {
 public:
  // Initializes the BOOT and KEY GPIOs and the AXP2101 power-key interrupt
  // path. The GPIO keys remain usable even if the PMU is not present on I2C.
  bool begin();

  // Returns one button press event. Events are emitted once on press, after
  // debounce; holding a key does not repeat playback commands.
  bool poll(PhysicalButton& button);

  bool pmuAvailable() const { return pmu_available_; }

 private:
  struct GpioKey {
    int8_t pin;
    PhysicalButton button;
    bool stable_pressed;
    bool candidate_pressed;
    uint32_t candidate_since_ms;
  };

  bool pollGpio(GpioKey& key, uint32_t now);
  bool readRegister(uint8_t reg, uint8_t& value);
  bool writeRegister(uint8_t reg, uint8_t value);

  bool pmu_available_ = false;
  GpioKey keys_[2] = {};
};
