#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QMetaType>
#include <QString>

struct RawStorageVolume
{
    bool valid = false;
    bool ready = false;
    bool readOnly = false;
    QString mountPoint;
    QByteArray device;
    QByteArray fileSystemType;
    QByteArray subvolume;
    qint64 totalBytes = -1;
    qint64 freeBytes = -1;
    qint64 availableBytes = -1;
    QString error;
};

struct StorageReading
{
    bool available = false;
    double percentage = 0;
    bool readOnly = false;
    QString mountPoint;
    QByteArray device;
    QByteArray fileSystemType;
    QByteArray subvolume;
    qint64 totalBytes = 0;
    qint64 freeBytes = 0;
    qint64 availableBytes = 0;
    QString error;
};

struct StorageSnapshot
{
    quint64 sequence = 0;
    QDateTime collectedAtUtc;
    StorageReading system;
    StorageReading home;
};

Q_DECLARE_METATYPE(StorageSnapshot)
