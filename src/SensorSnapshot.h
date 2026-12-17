#pragma once

#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QVector>

struct RawSensorReading
{
    QString itemKey;
    QString driver;
    QString label;
    QString kind;
    QString source;
    bool available = false;
    qint64 rawValue = 0;
    bool hasHigh = false;
    bool hasCritical = false;
    qint64 highMilliC = 0;
    qint64 criticalMilliC = 0;
    QString error;
};

struct SensorSnapshot
{
    quint64 sequence = 0;
    QDateTime collectedAtUtc;
    QVector<RawSensorReading> readings;
    QString error;
    bool truncated = false;
};

Q_DECLARE_METATYPE(SensorSnapshot)
