#pragma once

#include "StorageSnapshot.h"

#include <QObject>

#include <functional>

class QTimer;

namespace LinuxStorage {
StorageReading normalize(const RawStorageVolume &raw);
}

class LinuxStorageProvider final : public QObject
{
    Q_OBJECT
public:
    using Reader = std::function<RawStorageVolume(const QString &)>;

    explicit LinuxStorageProvider(QString systemPath = QStringLiteral("/"),
                                  QString homePath = {}, int intervalMs = 5000,
                                  QObject *parent = nullptr, Reader reader = {},
                                  QString probeExecutable = {});

public slots:
    void start();
    void stop();
    void sampleNow();

signals:
    void snapshotReady(const StorageSnapshot &snapshot);

private:
    QString m_systemPath;
    QString m_homePath;
    int m_intervalMs;
    Reader m_reader;
    QString m_probeExecutable;
    QTimer *m_timer = nullptr;
    quint64 m_sequence = 0;
};
