#pragma once
#include "GpuSnapshot.h"
#include <QByteArray>
#include <QMap>

namespace GpuProbe {
constexpr qsizetype outputLimit = 65536;
constexpr qsizetype adapterLimit = 32;
struct NvidiaReading { QString uuid; QString pci; bool available = false; double percentage = 0; };
QString normalizedPci(const QString &text);
bool parsePercentage(const QByteArray &bytes, double &percentage);
bool parseNvidia(const QByteArray &bytes, QVector<NvidiaReading> &rows);
GpuSnapshot collect(const QString &drmRoot, const QString &nvidiaExecutable = {});
QByteArray encode(const GpuSnapshot &snapshot);
bool decode(const QByteArray &payload, GpuSnapshot &snapshot, QString &error);
}
