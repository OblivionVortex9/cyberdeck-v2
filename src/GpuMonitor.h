#pragma once
#include "LinuxGpuProvider.h"
#include <QPointer>
#include <QThread>
#include <QTimer>
class GpuModel;
class GpuMonitor final : public QObject {
    Q_OBJECT
public:
    explicit GpuMonitor(GpuModel *model, QObject *parent = nullptr, QString drmRoot = QStringLiteral("/sys/class/drm"),
                        int intervalMs = 2000, LinuxGpuProvider::Reader reader = {}, QString probeExecutable = {});
    ~GpuMonitor() override;
    bool isRunning() const;
public slots:
    void start();
    void stop();
private:
    QPointer<GpuModel> m_model;
    QString m_root;
    int m_interval;
    LinuxGpuProvider::Reader m_reader;
    QString m_program;
    QThread m_thread;
    QTimer m_staleTimer;
    QPointer<LinuxGpuProvider> m_provider;
    quint64 m_generation=0;
    bool m_running=false;
};
