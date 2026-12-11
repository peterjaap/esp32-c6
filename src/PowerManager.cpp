#include "PowerManager.h"

#include <Wire.h>

#define XPOWERS_CHIP_AXP2101
#include <XPowersLib.h>

#include "BoardPins.h"

namespace {
XPowersPMU pmu;
}  // namespace

bool PowerManager::begin() {
  Wire.begin(BoardPins::kI2cSda, BoardPins::kI2cScl, 400000);
  if (!pmu.begin(Wire, BoardPins::kPmuAddress, BoardPins::kI2cSda,
                 BoardPins::kI2cScl)) {
    return false;
  }

  // Same rail and charger configuration as Waveshare's board support code.
  pmu.setVbusCurrentLimit(XPOWERS_AXP2101_VBUS_CUR_LIM_2000MA);
  if (pmu.getDC1Voltage() != 3300) pmu.setDC1Voltage(3300);
  if (pmu.getALDO1Voltage() != 3300) pmu.setALDO1Voltage(3300);
  if (pmu.getALDO2Voltage() != 3300) pmu.setALDO2Voltage(3300);
  if (pmu.getALDO3Voltage() != 3300) pmu.setALDO3Voltage(3300);
  if (pmu.getALDO4Voltage() != 3300) pmu.setALDO4Voltage(3300);
  pmu.setPrechargeCurr(XPOWERS_AXP2101_PRECHARGE_50MA);
  pmu.setChargerConstantCurr(XPOWERS_AXP2101_CHG_CUR_500MA);
  pmu.setChargerTerminationCurr(XPOWERS_AXP2101_CHG_ITERM_50MA);
  available_ = true;
  return true;
}

void PowerManager::resetDisplay() {
  if (!available_) {
    return;
  }
  pmu.enableALDO3();
  delay(100);
  pmu.disableALDO3();
  delay(100);
  pmu.enableALDO3();
  delay(100);
}
