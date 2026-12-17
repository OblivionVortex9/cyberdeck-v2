#pragma once
#include "NetworkTracker.h"
#include <QObject>
#include <QPointer>
#include <functional>
#include <array>
class QTimer;
class QProcess;
class QSocketNotifier;

class LinuxNetworkProvider final : public QObject {
    Q_OBJECT
public:
    using InventoryReader = std::function<NetworkInventory()>;
    using ProbeReader = std::function<NetworkProbeResult(const QString &)>;
    explicit LinuxNetworkProvider(NetworkConfig config = {}, QObject *parent = nullptr,
                                  InventoryReader inventory = {}, ProbeReader probe = {});
    ~LinuxNetworkProvider() override;
    static NetworkInventory discover(const QString &routePath = QStringLiteral("/proc/net/route"));
public slots:
    void start();
    void stop();
    void refresh();
signals:
    void snapshotReady(const NetworkSnapshot &snapshot);
private:
    void publish();
    void beginProbes();
    void beginProbe(int row);
    void openNetlink();
    void consumeNetlink();
    NetworkConfig m_config;
    InventoryReader m_inventoryReader;
    ProbeReader m_probeReader;
    NetworkTracker m_tracker;
    NetworkInventory m_inventory;
    QTimer *m_inventoryTimer = nullptr, *m_probeTimer = nullptr;
    std::array<QPointer<QProcess>, 2> m_processes;
    QString m_ping;
    quint64 m_sequence = 0;
    bool m_running = false;
    int m_activeIndex = 0, m_netlink = -1;
    QSocketNotifier *m_notifier = nullptr;
    QString m_linkWarning;
};
