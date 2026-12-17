#pragma once

#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QtGlobal>

// A missing reading never carries a usable percentage. Consumers must check
// available before displaying percentage; zero is a valid measured value.
struct HardwareReading
{
    bool available = false;
    double percentage = 0;
    QString error;
};

struct SystemSnapshot
{
    quint64 sequence = 0;
    QDateTime collectedAtUtc;
    HardwareReading cpu;
    HardwareReading memory;
    quint64 memoryTotalBytes = 0;
    quint64 memoryAvailableBytes = 0;
};

Q_DECLARE_METATYPE(SystemSnapshot)
