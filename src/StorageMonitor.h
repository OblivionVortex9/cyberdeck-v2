#pragma once

#include "LinuxStorageProvider.h"

#include <QObject>
#include <QPointer>
#include <QThread>
#include <QTimer>

class StorageModel;

class StorageMonitor final : public QObject
{
    Q_OBJECT
public:
    explicit StorageMonitor(StorageModel *model, QString systemPath = QStringLiteral("/"), QString homePath = {},
                            int intervalMs = 5000, QObject *parent = nullptr,
                            LinuxStorageProvider::Reader reader = {}, QString probeExecutable = {});
    ~StorageMonitor() override;
    bool isRunning() const;

public slots:
    void start();
    void stop();

private:
    QPointer<StorageModel> m_model;
    QString m_systemPath;
    QString m_homePath;
    int m_intervalMs;
    LinuxStorageProvider::Reader m_reader;
    QString m_probeExecutable;
    QThread m_thread;
    QPointer<LinuxStorageProvider> m_provider;
    QTimer m_staleTimer;
    quint64 m_generation = 0;
    bool m_running = false;
};
