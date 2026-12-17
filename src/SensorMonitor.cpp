#include "SensorMonitor.h"
#include "SensorModel.h"
#include "LinuxSensorProvider.h"

#include <utility>

SensorMonitor::SensorMonitor(SensorModel *model, QObject *parent, QString hwmonRoot, QString thermalRoot,
                               int intervalMs, QString probeExecutable)
    : QObject(parent), m_model(model), m_hwmonRoot(std::move(hwmonRoot)), m_thermalRoot(std::move(thermalRoot))
    , m_intervalMs(intervalMs), m_probeExecutable(std::move(probeExecutable))
{
    qRegisterMetaType<SensorSnapshot>();
    m_thread.setObjectName(QStringLiteral("Linux sensor provider"));
    m_staleTimer.setInterval(1000);
    connect(&m_staleTimer, &QTimer::timeout, this, [this] { if (m_model) m_model->checkStale(QDateTime::currentDateTimeUtc()); });
}

SensorMonitor::~SensorMonitor() { stop(); }
bool SensorMonitor::isRunning() const { return m_running; }

void SensorMonitor::start()
{
    if (m_running || !m_model) return;
    m_model->reset();
    m_running = true;
    const quint64 generation = ++m_generation;
    m_provider = new LinuxSensorProvider(m_hwmonRoot, m_thermalRoot, m_intervalMs, nullptr, m_probeExecutable);
    m_provider->moveToThread(&m_thread);
    connect(&m_thread, &QThread::started, m_provider, &LinuxSensorProvider::start);
    connect(&m_thread, &QThread::finished, m_provider, &QObject::deleteLater);
    connect(m_provider, &LinuxSensorProvider::snapshotReady, this, [this, generation](const SensorSnapshot &snapshot) {
        if (m_running && generation == m_generation && m_model) m_model->applySnapshot(snapshot);
    }, Qt::QueuedConnection);
    m_staleTimer.start();
    m_thread.start();
}

void SensorMonitor::stop()
{
    if (!m_running) return;
    m_running = false;
    ++m_generation;
    m_staleTimer.stop();
    if (m_thread.isRunning() && m_provider) QMetaObject::invokeMethod(m_provider, "stop", Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
    m_provider = nullptr;
    if (m_model) m_model->markStopped();
}
