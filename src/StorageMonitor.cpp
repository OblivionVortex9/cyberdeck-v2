#include "StorageMonitor.h"
#include "StorageModel.h"

#include <utility>

StorageMonitor::StorageMonitor(StorageModel *model, QString systemPath, QString homePath, int intervalMs,
                               QObject *parent, LinuxStorageProvider::Reader reader, QString probeExecutable)
    : QObject(parent), m_model(model), m_systemPath(std::move(systemPath)), m_homePath(std::move(homePath))
    , m_intervalMs(intervalMs), m_reader(std::move(reader)), m_probeExecutable(std::move(probeExecutable))
{
    qRegisterMetaType<StorageSnapshot>();
    m_thread.setObjectName(QStringLiteral("Linux storage provider"));
    m_staleTimer.setInterval(1000);
    connect(&m_staleTimer, &QTimer::timeout, this, [this] {
        if (m_model) m_model->checkStale(QDateTime::currentDateTimeUtc());
    });
}

StorageMonitor::~StorageMonitor() { stop(); }
bool StorageMonitor::isRunning() const { return m_running; }

void StorageMonitor::start()
{
    if (m_running || !m_model) return;
    m_model->reset();
    m_running = true;
    const quint64 generation = ++m_generation;
    m_provider = new LinuxStorageProvider(m_systemPath, m_homePath, m_intervalMs, nullptr, m_reader, m_probeExecutable);
    m_provider->moveToThread(&m_thread);
    connect(&m_thread, &QThread::started, m_provider, &LinuxStorageProvider::start);
    connect(&m_thread, &QThread::finished, m_provider, &QObject::deleteLater);
    connect(m_provider, &LinuxStorageProvider::snapshotReady, this,
            [this, generation](const StorageSnapshot &snapshot) {
        if (m_running && generation == m_generation && m_model) m_model->applySnapshot(snapshot);
    }, Qt::QueuedConnection);
    m_staleTimer.start();
    m_thread.start();
}

void StorageMonitor::stop()
{
    if (!m_running) return;
    m_running = false;
    ++m_generation;
    m_staleTimer.stop();
    if (m_thread.isRunning() && m_provider) {
        QMetaObject::invokeMethod(m_provider, "stop", Qt::BlockingQueuedConnection);
    }
    m_thread.quit();
    m_thread.wait();
    m_provider = nullptr;
    if (m_model) m_model->markStopped();
}
