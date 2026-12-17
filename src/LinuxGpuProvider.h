#pragma once
#include "GpuSnapshot.h"
#include <QObject>
#include <functional>
class QTimer;
class LinuxGpuProvider final : public QObject {
    Q_OBJECT
public:
    using Reader = std::function<GpuSnapshot()>;
    explicit LinuxGpuProvider(QString drmRoot = QStringLiteral("/sys/class/drm"), int intervalMs = 2000,
                              QObject *parent = nullptr, Reader reader = {}, QString probeExecutable = {});
public slots:
    void start();
    void stop();
    void sampleNow();
signals:
    void snapshotReady(const GpuSnapshot &snapshot);
private:
    QString m_drmRoot;
    int m_intervalMs;
    Reader m_reader;
    QString m_probeExecutable;
    QTimer *m_timer = nullptr;
    quint64 m_sequence = 0;
};
