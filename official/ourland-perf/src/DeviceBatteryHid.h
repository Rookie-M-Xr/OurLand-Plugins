#pragma once

#include "DeviceBattery.h"

#include <QVector>

// Read-only HID / 2.4G battery scan. Portions derived from BrimDeck
// (https://github.com/MoFeng2223/BrimDeck), Apache License 2.0.
namespace DeviceBatteryHid {
QVector<BatteryDevice> scan();
}

