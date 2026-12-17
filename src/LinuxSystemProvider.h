#pragma once

#include "SystemSnapshot.h"

#include <QByteArray>
#include <QObject>
#include <QString>

#include <array>

class QTimer;

namespace LinuxProc {
struct CpuCounters
{
    bool valid = false;
    quint64 total = 0;
    quint64 idle = 0;
    QString error;
    // user, nice, system, idle, iowait, irq, softirq, steal. The guest fields
    // are already included in user/nice and must not be added a second time.
    std::array<quint64, 8> counters{};
    int count = 0;
};

struct MemoryReading
{
    HardwareReading reading;
    quint64 totalBytes = 0;
    quint64 availableBytes = 0;
};

// Pure parsing/calculation functions; callers can exercise them with fixtures
// without touching /proc or starting a thread.
CpuCounters parseCpuStat(const QByteArray &contents);
HardwareReading cpuUsage(const CpuCounters &previous, const CpuCounters &current);
MemoryReading parseMemoryInfo(const QByteArray &contents);
} // namespace LinuxProc

// Worker actor. Move this object to its dedicated QThread before calling
// start through a queued connection. All slots, timer callbacks and file I/O
// then run in that thread. Stop it there before quitting/joining the thread;
// arrange deletion with QThread::finished -> QObject::deleteLater.
class LinuxSystemProvider final : public QObject
{
    Q_OBJECT

public:
    explicit LinuxSystemProvider(QString procRoot = QStringLiteral("/proc"),
                                 int intervalMs = 1000, QObject *parent = nullptr);

public slots:
    void start();
    void stop();
    void sampleNow();

signals:
    void snapshotReady(const SystemSnapshot &snapshot);

private:
    QString m_procRoot;
    int m_intervalMs;
    QTimer *m_timer = nullptr;
    quint64 m_sequence = 0;
    LinuxProc::CpuCounters m_previous;
};
