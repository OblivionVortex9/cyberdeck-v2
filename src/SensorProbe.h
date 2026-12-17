#pragma once

#include "SensorSnapshot.h"

#include <QByteArray>

namespace SensorProbe {
constexpr int maximumReadings = 128;
constexpr qsizetype outputLimit = 256 * 1024;
SensorSnapshot collect(const QString &hwmonRoot, const QString &thermalRoot);
QByteArray encode(const SensorSnapshot &inventory);
bool decode(const QByteArray &payload, SensorSnapshot &inventory, QString &error);
}
