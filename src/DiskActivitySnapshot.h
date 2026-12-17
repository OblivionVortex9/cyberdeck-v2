#pragma once

#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QVector>

struct DiskActivityReading
{
    QString itemKey;
    QString displayName;
    bool available = false;
    double percentage = 0;
    QString detail;
};

struct DiskActivitySnapshot
{
    quint64 sequence = 0;
    QDateTime collectedAtUtc;
    qint64 sampleWindowMs = 0;
    QVector<DiskActivityReading> readings;
    QString summary;
    QString error;
    bool truncated = false;
};

Q_DECLARE_METATYPE(DiskActivitySnapshot)
