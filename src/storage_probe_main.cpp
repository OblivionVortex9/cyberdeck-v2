#include "StorageProbe.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStorageInfo>

#include <cstdio>

namespace {
RawStorageVolume readVolume(const QString &path)
{
    // A fresh object performs a fresh filesystem query; no cached root()
    // singleton or previously sampled QStorageInfo instance is reused.
    const QStorageInfo storage(path);
    RawStorageVolume raw;
    raw.valid = storage.isValid();
    raw.ready = storage.isReady();
    raw.readOnly = storage.isReadOnly();
    raw.mountPoint = storage.rootPath();
    raw.device = storage.device();
    raw.fileSystemType = storage.fileSystemType();
    raw.subvolume = storage.subvolume();
    if (!raw.valid) {
        raw.error = QStringLiteral("Storage volume is not mounted or accessible");
    } else if (!raw.ready) {
        raw.error = QStringLiteral("Storage volume is not ready");
    } else {
        raw.totalBytes = storage.bytesTotal();
        raw.freeBytes = storage.bytesFree();
        raw.availableBytes = storage.bytesAvailable();
    }
    return raw;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (argc != 3) return 2;
    const QString systemPath = QString::fromLocal8Bit(argv[1]);
    const QString requestedHome = QString::fromLocal8Bit(argv[2]);
    const QString homePath = requestedHome.isEmpty() ? QDir::homePath() : requestedHome;
    const RawStoragePair volumes{readVolume(systemPath), readVolume(homePath)};
    const QByteArray output = StorageProbe::encode(volumes);
    if (output.size() > StorageProbe::outputLimit) return 3;
    QFile standardOutput;
    if (!standardOutput.open(stdout, QIODevice::WriteOnly)) return 4;
    qint64 written = 0;
    while (written < output.size()) {
        const qint64 count = standardOutput.write(output.constData() + written, output.size() - written);
        if (count <= 0) return 4;
        written += count;
    }
    return standardOutput.flush() ? 0 : 4;
}
