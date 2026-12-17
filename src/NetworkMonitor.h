#pragma once
#include "LinuxNetworkProvider.h"
#include "LinuxVpnProvider.h"
#include <QPointer>
#include <QThread>
#include <QTimer>
class NetworkModel;
class NetworkMonitor final : public QObject {
    Q_OBJECT
public:
    explicit NetworkMonitor(NetworkModel *model, QObject *parent = nullptr, NetworkConfig config = {},
                            LinuxNetworkProvider::InventoryReader inventory = {}, LinuxNetworkProvider::ProbeReader probe = {}, VpnConfig vpnConfig = {});
    ~NetworkMonitor() override;
    bool isRunning() const { return m_running; }
public slots:
    void start();
    void stop();
private:
    QPointer<NetworkModel> m_model;
    NetworkConfig m_config;
    VpnConfig m_vpnConfig;
    LinuxNetworkProvider::InventoryReader m_inventory;
    LinuxNetworkProvider::ProbeReader m_probe;
    QThread m_thread;
    QPointer<LinuxNetworkProvider> m_provider;
    QPointer<LinuxVpnProvider> m_vpnProvider;
    QTimer m_staleTimer;
    bool m_running = false;
    quint64 m_generation = 0;
};
