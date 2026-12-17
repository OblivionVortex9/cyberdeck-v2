#pragma once
#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QVector>

struct GpuReading {
    QString itemKey;
    QString displayName;
    bool available = false;
    double percentage = 0;
    QString detail;
};
struct GpuSnapshot {
    quint64 sequence = 0;
    QDateTime collectedAtUtc;
    QVector<GpuReading> readings;
    QString error;
};
Q_DECLARE_METATYPE(GpuSnapshot)
