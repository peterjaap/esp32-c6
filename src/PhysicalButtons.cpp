#include "PhysicalButtons.h"

#include <Wire.h>

#include "BoardPins.h"

namespace {

// The lower PWR key is connected to AXP2101 PWRON, not to an ESP32 GPIO.
// AXP2101's PKEY short-press event is INTSTS2 bit 3 (register 0x49).
constexpr uint8_t kPmuAddress = 0x34;
constexpr uint8_t kPmuInterruptEnable2 = 0x41;
constexpr uint8_t kPmuInterruptStatus2 = 0x49;
constexpr uint8_t kPmuPkeyShortMask = 0x08;
constexpr uint32_t kDebounceMs = 35;
}  // namespace

bool PhysicalButtons::begin() {
  keys_[0] = {BoardPins::kBootButton, PhysicalButton::kBoot, false, false, 0};
  keys_[1] = {BoardPins::kUserButton, PhysicalButton::kUser, false, false, 0};
  for (GpioKey& key : keys_) {
    pinMode(key.pin, INPUT_PULLUP);
    const bool pressed = digitalRead(key.pin) == LOW;
    key.stable_pressed = pressed;
    key.candidate_pressed = pressed;
    key.candidate_since_ms = millis();
  }

  // Probe the PMU on the same I2C bus used by the touch controller. The board
  // exposes the PWR key only through the AXP2101 PWRON input, so there is no
  // second ESP32 GPIO to read here.
  Wire.beginTransmission(kPmuAddress);
  if (Wire.endTransmission(true) != 0) {
    return true;
  }

  // Clear a stale press before enabling this one interrupt source. The
  // register is write-one-to-clear, so unrelated status bits are untouched.
  writeRegister(kPmuInterruptStatus2, kPmuPkeyShortMask);

  uint8_t interrupt_enable = 0;
  if (!readRegister(kPmuInterruptEnable2, interrupt_enable) ||
      !writeRegister(kPmuInterruptEnable2,
                     interrupt_enable | kPmuPkeyShortMask)) {
    return true;
  }

  // Avoid turning a press that happened during setup into a command.
  writeRegister(kPmuInterruptStatus2, kPmuPkeyShortMask);
  pmu_available_ = true;
  return true;
}

bool PhysicalButtons::poll(PhysicalButton& button) {
  button = PhysicalButton::kNone;
  const uint32_t now = millis();

  for (GpioKey& key : keys_) {
    if (pollGpio(key, now)) {
      button = key.button;
      return true;
    }
  }

  if (!pmu_available_) {
    return false;
  }

  uint8_t status = 0;
  if (!readRegister(kPmuInterruptStatus2, status) ||
      (status & kPmuPkeyShortMask) == 0) {
    return false;
  }

  // AXP2101 status bits are sticky until explicitly cleared. Clear only the
  // short power-key bit, leaving any other PMU status for its owner.
  writeRegister(kPmuInterruptStatus2, kPmuPkeyShortMask);
  button = PhysicalButton::kPower;
  return true;
}

bool PhysicalButtons::pollGpio(GpioKey& key, uint32_t now) {
  const bool pressed = digitalRead(key.pin) == LOW;
  if (pressed != key.candidate_pressed) {
    key.candidate_pressed = pressed;
    key.candidate_since_ms = now;
  }
  if (key.candidate_pressed != key.stable_pressed &&
      static_cast<uint32_t>(now - key.candidate_since_ms) >= kDebounceMs) {
    key.stable_pressed = key.candidate_pressed;
    return key.stable_pressed;
  }
  return false;
}

bool PhysicalButtons::readRegister(uint8_t reg, uint8_t& value) {
  Wire.beginTransmission(kPmuAddress);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  const size_t received = Wire.requestFrom(kPmuAddress, 1, true);
  if (received != 1 || !Wire.available()) {
    while (Wire.available()) {
      Wire.read();
    }
    return false;
  }
  value = static_cast<uint8_t>(Wire.read());
  return true;
}

bool PhysicalButtons::writeRegister(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(kPmuAddress);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission(true) == 0;
}
