#pragma once

#include "WorkspaceSnapshot.h"

#include <QObject>
#include <functional>

class QTimer;

class LinuxWorkspaceProvider final : public QObject
{
    Q_OBJECT
public:
    using Reader = std::function<WorkspaceSnapshot()>;
    explicit LinuxWorkspaceProvider(int intervalMs = 5000, QObject *parent = nullptr,
                                    Reader reader = {}, QString probeExecutable = {});
public slots:
    void start();
    void stop();
    void sampleNow();
signals:
    void snapshotReady(const WorkspaceSnapshot &snapshot);
private:
    int m_intervalMs;
    Reader m_reader;
    QString m_probeExecutable;
    QTimer *m_timer = nullptr;
    quint64 m_sequence = 0;
};
