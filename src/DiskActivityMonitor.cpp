#include "DiskActivityMonitor.h"
#include "DiskActivityModel.h"
#include "LinuxDiskActivityProvider.h"
#include <utility>

DiskActivityMonitor::DiskActivityMonitor(DiskActivityModel *model, QString sysBlockRoot,
    QString diskstatsPath, int intervalMs, QObject *parent)
    : QObject(parent), m_model(model), m_sysBlockRoot(std::move(sysBlockRoot)),
      m_diskstatsPath(std::move(diskstatsPath)), m_intervalMs(intervalMs)
{
    qRegisterMetaType<DiskActivitySnapshot>();
    m_thread.setObjectName(QStringLiteral("Linux disk activity provider"));
    m_staleTimer.setInterval(1000);
    connect(&m_staleTimer,&QTimer::timeout,this,[this] { if (m_model) m_model->checkStale(QDateTime::currentDateTimeUtc()); });
}
DiskActivityMonitor::~DiskActivityMonitor() { stop(); }
bool DiskActivityMonitor::isRunning() const { return m_running; }
void DiskActivityMonitor::start()
{
    if (m_running || !m_model) return;
    m_model->reset(); m_running = true;
    const auto generation = ++m_generation;
    m_provider = new LinuxDiskActivityProvider(m_sysBlockRoot,m_diskstatsPath,m_intervalMs);
    m_provider->moveToThread(&m_thread);
    connect(&m_thread,&QThread::started,m_provider,&LinuxDiskActivityProvider::start);
    connect(&m_thread,&QThread::finished,m_provider,&QObject::deleteLater);
    connect(m_provider,&LinuxDiskActivityProvider::snapshotReady,this,[this,generation](const DiskActivitySnapshot &snapshot) {
        if (m_running && generation == m_generation && m_model) m_model->applySnapshot(snapshot);
    },Qt::QueuedConnection);
    m_staleTimer.start(); m_thread.start();
}
void DiskActivityMonitor::stop()
{
    if (!m_running) return;
    m_running = false; ++m_generation; m_staleTimer.stop();
    if (m_thread.isRunning() && m_provider) QMetaObject::invokeMethod(m_provider,"stop",Qt::BlockingQueuedConnection);
    m_thread.quit(); m_thread.wait(); m_provider = nullptr;
    if (m_model) m_model->markStopped();
}
