#include "NetworkMonitor.h"
#include "NetworkModel.h"

NetworkMonitor::NetworkMonitor(NetworkModel *model, QObject *parent, NetworkConfig config,
                               LinuxNetworkProvider::InventoryReader inventory, LinuxNetworkProvider::ProbeReader probe, VpnConfig vpnConfig)
    : QObject(parent), m_model(model), m_config(std::move(config)), m_vpnConfig(std::move(vpnConfig)), m_inventory(std::move(inventory)), m_probe(std::move(probe))
{
    qRegisterMetaType<NetworkSnapshot>(); qRegisterMetaType<VpnSnapshot>(); m_thread.setObjectName(QStringLiteral("Linux network provider"));
    m_staleTimer.setInterval(1000); connect(&m_staleTimer, &QTimer::timeout, this, [this] {
        if (m_model) m_model->checkStale(QDateTime::currentDateTimeUtc());
    });
}
NetworkMonitor::~NetworkMonitor() { stop(); }
void NetworkMonitor::start()
{
    if (m_running || !m_model) return;
    m_model->reset(); m_running = true; const auto generation = ++m_generation;
    m_provider = new LinuxNetworkProvider(m_config, nullptr, m_inventory, m_probe); m_provider->moveToThread(&m_thread);
    m_vpnProvider = new LinuxVpnProvider(m_vpnConfig); m_vpnProvider->moveToThread(&m_thread);
    connect(&m_thread, &QThread::started, m_vpnProvider, &LinuxVpnProvider::start);
    connect(&m_thread, &QThread::finished, m_vpnProvider, &QObject::deleteLater);
    connect(m_vpnProvider, &LinuxVpnProvider::snapshotReady, this, [this, generation](const VpnSnapshot &snapshot) {
        if (m_running && generation == m_generation && m_model) m_model->vpnModel()->applySnapshot(snapshot);
    }, Qt::QueuedConnection);
    connect(&m_thread, &QThread::started, m_provider, &LinuxNetworkProvider::start);
    connect(&m_thread, &QThread::finished, m_provider, &QObject::deleteLater);
    connect(m_provider, &LinuxNetworkProvider::snapshotReady, this, [this, generation](const NetworkSnapshot &snapshot) {
        if (m_running && generation == m_generation && m_model) m_model->applySnapshot(snapshot);
    }, Qt::QueuedConnection);
    m_staleTimer.start(); m_thread.start();
}
void NetworkMonitor::stop()
{
    if (!m_running) return;
    m_running = false; ++m_generation; m_staleTimer.stop();
    if (m_thread.isRunning() && m_provider) QMetaObject::invokeMethod(m_provider, "stop", Qt::BlockingQueuedConnection);
    if (m_thread.isRunning() && m_vpnProvider) QMetaObject::invokeMethod(m_vpnProvider, "stop", Qt::BlockingQueuedConnection);
    m_thread.quit(); m_thread.wait(); m_provider = nullptr; m_vpnProvider = nullptr; if (m_model) m_model->markStopped();
}
