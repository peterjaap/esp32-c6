#pragma once

#include <stdint.h>

// Waveshare ESP32-C6-Touch-AMOLED-2.16 pin map. Source: Waveshare's Arduino
// examples (user_config.h) and the XiaoZhi board config for this board.
namespace BoardPins {
// Shared I2C bus: AXP2101 PMU, CST9220 touch, QMI8658 IMU, PCF85063 RTC and
// the ES8311/ES7210 audio codecs.
inline constexpr int8_t kI2cSda = 8;
inline constexpr int8_t kI2cScl = 7;

// CO5300 AMOLED over QSPI. The panel has no reset GPIO: its supply (AXP2101
// ALDO3) is power-cycled instead.
inline constexpr int8_t kLcdCs = 15;
inline constexpr int8_t kLcdSclk = 0;
inline constexpr int8_t kLcdSdio0 = 1;
inline constexpr int8_t kLcdSdio1 = 2;
inline constexpr int8_t kLcdSdio2 = 3;
inline constexpr int8_t kLcdSdio3 = 4;

// The microSD slot shares SCLK/SDIO0/SDIO1 with the display. Its chip select
// is held high so the card never answers display traffic.
inline constexpr int8_t kSdCs = 6;

// CST9220 touch controller.
inline constexpr int8_t kTouchReset = 11;
inline constexpr int8_t kTouchInterrupt = 5;
inline constexpr uint8_t kTouchAddress = 0x5A;

// Keys, seen from the front with USB at the bottom (schematic Key1..Key3):
// BOOT on GPIO9 and KEY on GPIO10, both active low with external pull-ups.
// The PWR key goes to AXP2101 PWRON and is read through the PMU.
inline constexpr int8_t kBootButton = 9;
inline constexpr int8_t kUserButton = 10;

// The panel's native top edge is on the right when USB points down, so the
// upright default is rotation 3.
inline constexpr uint8_t kDefaultRotation = 3;

inline constexpr uint8_t kPmuAddress = 0x34;
inline constexpr uint8_t kImuAddress = 0x6B;
}  // namespace BoardPins
