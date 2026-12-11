#include "TouchController.h"

#include <Wire.h>

#include "BoardPins.h"

namespace {
using namespace BoardPins;

constexpr int16_t kDisplaySize = 480;
constexpr uint8_t kReportLength = 10;
constexpr uint8_t kReportMarker = 0xAB;
constexpr uint8_t kFingerDown = 0x06;

// Mapping from CST9220 coordinates to the native panel orientation.
// Calibrated on the device with hwtest: raw coordinates already match.
constexpr bool kSwapXY = false;
constexpr bool kMirrorX = false;
constexpr bool kMirrorY = false;
}  // namespace

bool TouchController::begin() {
  pinMode(kTouchInterrupt, INPUT_PULLUP);
  pinMode(kTouchReset, OUTPUT);
  digitalWrite(kTouchReset, HIGH);
  delay(20);
  digitalWrite(kTouchReset, LOW);
  delay(20);
  digitalWrite(kTouchReset, HIGH);
  delay(200);

  Wire.beginTransmission(kTouchAddress);
  return Wire.endTransmission(true) == 0;
}

bool TouchController::readRaw(int16_t& raw_x, int16_t& raw_y) {
  Wire.beginTransmission(kTouchAddress);
  Wire.write(0xD0);
  Wire.write(0x00);
  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  uint8_t data[kReportLength] = {};
  const size_t received = Wire.requestFrom(kTouchAddress, kReportLength, true);
  if (received != kReportLength) {
    while (Wire.available()) {
      Wire.read();
    }
    return false;
  }
  for (uint8_t i = 0; i < kReportLength; ++i) {
    data[i] = static_cast<uint8_t>(Wire.read());
  }

  if (data[6] != kReportMarker) {
    return false;
  }
  const uint8_t points = data[5] & 0x7F;
  if (points == 0 || (data[0] & 0x0F) != kFingerDown) {
    return false;
  }

  raw_x = static_cast<int16_t>((data[1] << 4) | (data[3] >> 4));
  raw_y = static_cast<int16_t>((data[2] << 4) | (data[3] & 0x0F));
  return true;
}

bool TouchController::read(TouchPoint& point) {
  int16_t raw_x = 0;
  int16_t raw_y = 0;
  if (!readRaw(raw_x, raw_y)) {
    return false;
  }

  int16_t x = kSwapXY ? raw_y : raw_x;
  int16_t y = kSwapXY ? raw_x : raw_y;
  if (kMirrorX) x = kDisplaySize - 1 - x;
  if (kMirrorY) y = kDisplaySize - 1 - y;
  if (x < 0 || y < 0 || x >= kDisplaySize || y >= kDisplaySize) {
    return false;
  }

  constexpr int16_t last = kDisplaySize - 1;
  switch (rotation_) {
    case 1:
      point.x = y;
      point.y = last - x;
      break;
    case 2:
      point.x = last - x;
      point.y = last - y;
      break;
    case 3:
      point.x = last - y;
      point.y = x;
      break;
    default:
      point.x = x;
      point.y = y;
      break;
  }
  return true;
}
