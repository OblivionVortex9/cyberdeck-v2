#include "WorkspaceMonitor.h"
#include "WorkspaceModel.h"

#include <utility>

WorkspaceMonitor::WorkspaceMonitor(WorkspaceModel *model, QObject *parent, int intervalMs,
                                  QString probeExecutable, LinuxWorkspaceProvider::Reader reader)
    : QObject(parent), m_model(model), m_intervalMs(intervalMs), m_probeExecutable(std::move(probeExecutable)), m_reader(std::move(reader))
{
    qRegisterMetaType<WorkspaceSnapshot>();
    m_thread.setObjectName(QStringLiteral("Linux workspace provider"));
    m_clockTimer.setInterval(1000);
    connect(&m_clockTimer, &QTimer::timeout, this, [this] {
        if (m_model) {
            const auto now = QDateTime::currentDateTime();
            m_model->updateClock(now);
            m_model->checkStale(now.toUTC());
        }
    });
}

WorkspaceMonitor::~WorkspaceMonitor() { stop(); }
bool WorkspaceMonitor::isRunning() const { return m_running; }

void WorkspaceMonitor::start()
{
    if (m_running || !m_model) return;
    m_model->reset();
    m_model->updateClock(QDateTime::currentDateTime());
    m_running = true;
    const quint64 generation = ++m_generation;
    m_provider = new LinuxWorkspaceProvider(m_intervalMs, nullptr, m_reader, m_probeExecutable);
    m_provider->moveToThread(&m_thread);
    connect(&m_thread, &QThread::started, m_provider, &LinuxWorkspaceProvider::start);
    connect(&m_thread, &QThread::finished, m_provider, &QObject::deleteLater);
    connect(m_provider, &LinuxWorkspaceProvider::snapshotReady, this,
            [this, generation](const WorkspaceSnapshot &snapshot) {
        if (m_running && generation == m_generation && m_model) m_model->applySnapshot(snapshot);
    }, Qt::QueuedConnection);
    m_clockTimer.start();
    m_thread.start();
}

void WorkspaceMonitor::stop()
{
    if (!m_running) return;
    m_running = false;
    ++m_generation;
    m_clockTimer.stop();
    if (m_thread.isRunning() && m_provider)
        QMetaObject::invokeMethod(m_provider, "stop", Qt::BlockingQueuedConnection);
    m_thread.quit();
    m_thread.wait();
    m_provider = nullptr;
    if (m_model) m_model->markStopped();
}
