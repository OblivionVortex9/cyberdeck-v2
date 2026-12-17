#pragma once

#include <QObject>
#include <QPointer>
#include <QThread>
#include <QTimer>

class DiskActivityModel;
class LinuxDiskActivityProvider;

class DiskActivityMonitor final : public QObject
{
    Q_OBJECT
public:
    explicit DiskActivityMonitor(DiskActivityModel *model,
        QString sysBlockRoot = QStringLiteral("/sys/class/block"),
        QString diskstatsPath = QStringLiteral("/proc/diskstats"),
        int intervalMs = 1000, QObject *parent = nullptr);
    ~DiskActivityMonitor() override;
    bool isRunning() const;
public slots:
    void start();
    void stop();
private:
    QPointer<DiskActivityModel> m_model;
    QString m_sysBlockRoot, m_diskstatsPath;
    int m_intervalMs;
    QThread m_thread;
    QPointer<LinuxDiskActivityProvider> m_provider;
    QTimer m_staleTimer;
    quint64 m_generation = 0;
    bool m_running = false;
};
