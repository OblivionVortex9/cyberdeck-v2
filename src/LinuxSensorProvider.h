#pragma once

#include "SensorSnapshot.h"

#include <QObject>

class QTimer;

class LinuxSensorProvider final : public QObject
{
    Q_OBJECT
public:
    explicit LinuxSensorProvider(QString hwmonRoot = QStringLiteral("/sys/class/hwmon"),
                                 QString thermalRoot = QStringLiteral("/sys/class/thermal"),
                                 int intervalMs = 2000, QObject *parent = nullptr,
                                 QString probeExecutable = {});
public slots:
    void start();
    void stop();
    void sampleNow();
signals:
    void snapshotReady(const SensorSnapshot &snapshot);
private:
    QString m_hwmonRoot;
    QString m_thermalRoot;
    int m_intervalMs;
    QString m_probeExecutable;
    QTimer *m_timer = nullptr;
    quint64 m_sequence = 0;
};
