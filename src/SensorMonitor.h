#pragma once

#include <QObject>
#include <QPointer>
#include <QThread>
#include <QTimer>

class SensorModel;
class LinuxSensorProvider;

class SensorMonitor final : public QObject
{
    Q_OBJECT
public:
    explicit SensorMonitor(SensorModel *model, QObject *parent = nullptr,
                            QString hwmonRoot = QStringLiteral("/sys/class/hwmon"),
                            QString thermalRoot = QStringLiteral("/sys/class/thermal"),
                            int intervalMs = 2000, QString probeExecutable = {});
    ~SensorMonitor() override;
    bool isRunning() const;
public slots:
    void start();
    void stop();
private:
    QPointer<SensorModel> m_model;
    QString m_hwmonRoot;
    QString m_thermalRoot;
    int m_intervalMs;
    QString m_probeExecutable;
    QThread m_thread;
    QPointer<LinuxSensorProvider> m_provider;
    QTimer m_staleTimer;
    quint64 m_generation = 0;
    bool m_running = false;
};
