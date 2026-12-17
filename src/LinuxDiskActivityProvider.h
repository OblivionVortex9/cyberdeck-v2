#pragma once

#include "DiskActivitySnapshot.h"

#include <QHash>
#include <QObject>
#include <functional>

class QTimer;

struct DiskActivityDevice
{
    QString itemKey;
    QString deviceName;
    QString displayName;
    QString sysfsPath;
    quint32 major = 0;
    quint32 minor = 0;
};

struct DiskActivityInventory
{
    QVector<DiskActivityDevice> devices;
    QString error;
    bool truncated = false;
};

struct DiskActivityCounter
{
    QString deviceName;
    quint32 major = 0;
    quint32 minor = 0;
    quint64 busyMs = 0; // diskstats stat field 10 (io_ticks), never weighted time.
};

struct DiskActivityCounters
{
    // Keys are the decimal "major:minor" device number.
    QHash<QString, DiskActivityCounter> devices;
    QString error;
};

// Worker actor: move to the controller's QThread before starting. It reads only
// bounded procfs/sysfs files and owns no external process or network operation.
class LinuxDiskActivityProvider final : public QObject
{
    Q_OBJECT
public:
    using Clock = std::function<qint64()>; // monotonic milliseconds, for fixtures.
    static constexpr int maximumReadings = 128;
    static constexpr qint64 maximumRead = 1024 * 1024;
    static constexpr qint64 maximumSampleGapMs = 5000;
    explicit LinuxDiskActivityProvider(QString sysBlockRoot = QStringLiteral("/sys/class/block"),
                                       QString diskstatsPath = QStringLiteral("/proc/diskstats"),
                                       int intervalMs = 1000, QObject *parent = nullptr,
                                       Clock clock = {});
    static DiskActivityInventory discover(const QString &sysBlockRoot = QStringLiteral("/sys/class/block"));
    static DiskActivityCounters parseDiskstats(const QByteArray &contents);
    static DiskActivityReading calculate(const DiskActivityDevice &device,
                                         const DiskActivityCounter *previous,
                                         const DiskActivityCounter *current,
                                         qint64 sampleWindowMs);
public slots:
    void start();
    void stop();
    void sampleNow();
signals:
    void snapshotReady(const DiskActivitySnapshot &snapshot);
private:
    QString m_sysBlockRoot;
    QString m_diskstatsPath;
    int m_intervalMs;
    Clock m_clock;
    QTimer *m_timer = nullptr;
    QHash<QString, DiskActivityCounter> m_previous;
    qint64 m_previousTime = -1;
    quint64 m_sequence = 0;
    bool m_running = false;
};
