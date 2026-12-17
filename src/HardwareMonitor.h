#pragma once

#include <QObject>
#include <QPointer>
#include <QThread>
#include <QTimer>

class HardwareModel;
class LinuxSystemProvider;

// The model stays on the GUI thread; the provider and its polling timer do not.
class HardwareMonitor final : public QObject
{
    Q_OBJECT
public:
    explicit HardwareMonitor(HardwareModel *model, QString procRoot = QStringLiteral("/proc"),
                             int intervalMs = 1000, QObject *parent = nullptr);
    ~HardwareMonitor() override;
    bool isRunning() const;

public slots:
    void start();
    void stop();

private:
    QPointer<HardwareModel> m_model;
    QString m_procRoot;
    int m_intervalMs;
    QThread m_thread;
    QPointer<LinuxSystemProvider> m_provider;
    QTimer m_staleTimer;
    quint64 m_generation = 0;
    bool m_running = false;
};
