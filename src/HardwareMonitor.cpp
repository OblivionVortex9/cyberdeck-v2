#include "HardwareMonitor.h"

#include "HardwareModel.h"
#include "LinuxSystemProvider.h"

#include <utility>

HardwareMonitor::HardwareMonitor(HardwareModel *model, QString procRoot, int intervalMs, QObject *parent)
    : QObject(parent), m_model(model), m_procRoot(std::move(procRoot)), m_intervalMs(intervalMs)
{
    qRegisterMetaType<SystemSnapshot>();
    m_thread.setObjectName(QStringLiteral("Linux hardware provider"));
    m_staleTimer.setInterval(1000);
    connect(&m_staleTimer, &QTimer::timeout, this, [this] {
        if (m_model) m_model->checkStale(QDateTime::currentDateTimeUtc());
    });
}

HardwareMonitor::~HardwareMonitor() { stop(); }

bool HardwareMonitor::isRunning() const { return m_running; }

void HardwareMonitor::start()
{
    if (m_running || !m_model) return;
    m_model->reset();
    m_running = true;
    const quint64 generation = ++m_generation;
    m_provider = new LinuxSystemProvider(m_procRoot, m_intervalMs);
    m_provider->moveToThread(&m_thread);
    connect(&m_thread, &QThread::started, m_provider, &LinuxSystemProvider::start);
    connect(&m_thread, &QThread::finished, m_provider, &QObject::deleteLater);
    connect(m_provider, &LinuxSystemProvider::snapshotReady, this,
            [this, generation](const SystemSnapshot &snapshot) {
        if (m_running && generation == m_generation && m_model) m_model->applySnapshot(snapshot);
    }, Qt::QueuedConnection);
    m_staleTimer.start();
    m_thread.start();
}

void HardwareMonitor::stop()
{
    if (!m_running) return;
    m_running = false;
    ++m_generation; // Ignore results already queued before stop/restart.
    m_staleTimer.stop();
    if (m_thread.isRunning() && m_provider) {
        QMetaObject::invokeMethod(m_provider, "stop", Qt::BlockingQueuedConnection);
    }
    m_thread.quit();
    m_thread.wait();
    m_provider = nullptr;
    if (m_model) m_model->markStopped();
}
