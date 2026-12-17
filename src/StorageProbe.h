#pragma once

#include "StorageSnapshot.h"

struct RawStoragePair
{
    RawStorageVolume system;
    RawStorageVolume home;
};

namespace StorageProbe {
constexpr qsizetype outputLimit = 64 * 1024;

// Byte counts use decimal strings, retaining qint64 precision in JSON.
QByteArray encode(const RawStoragePair &volumes);
bool decode(const QByteArray &payload, RawStoragePair &volumes, QString &error);
}
