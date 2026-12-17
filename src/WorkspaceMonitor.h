#pragma once

#include "LinuxWorkspaceProvider.h"

#include <QObject>
#include <QPointer>
#include <QThread>
#include <QTimer>

class WorkspaceModel;

class WorkspaceMonitor final : public QObject
{
    Q_OBJECT
public:
    explicit WorkspaceMonitor(WorkspaceModel *model, QObject *parent = nullptr, int intervalMs = 5000,
                              QString probeExecutable = {}, LinuxWorkspaceProvider::Reader reader = {});
    ~WorkspaceMonitor() override;
    bool isRunning() const;
public slots:
    void start();
    void stop();
private:
    QPointer<WorkspaceModel> m_model;
    int m_intervalMs;
    QString m_probeExecutable;
    LinuxWorkspaceProvider::Reader m_reader;
    QThread m_thread;
    QPointer<LinuxWorkspaceProvider> m_provider;
    QTimer m_clockTimer;
    quint64 m_generation = 0;
    bool m_running = false;
};
