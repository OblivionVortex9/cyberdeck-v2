#pragma once
#include "NetworkSnapshot.h"
#include <array>

namespace LinuxNetwork {
struct Route { QString interfaceName, gateway; quint64 metric = 0; };
Route defaultRoute(const QByteArray &contents);
Route defaultIpv6Route(const QByteArray &contents);
NetworkProbeResult parsePing(const QByteArray &output, int exitCode);
bool validTarget(const QString &target);
// Decodes only sufficiently sized RTM_{NEW,DEL}LINK messages. Routes trigger a refresh separately.
QVector<QPair<int, bool>> linkEvents(const QByteArray &datagram);
}

class NetworkTracker {
public:
    explicit NetworkTracker(qint64 recoveryMs = 5000);
    void configure(const QString &internetTarget, bool internetEnabled);
    void inventory(const NetworkInventory &inventory, const QDateTime &now);
    void link(bool up, const QDateTime &now);
    void probe(int row, const NetworkProbeResult &result, const QDateTime &now);
    QVector<NetworkHealthReading> readings(const QDateTime &now);
    bool linkUp() const { return m_linkUp; }
    bool canProbe() const { return m_inventoryKnown && m_linkUp; }
    QString target(int row) const;
    bool enabled(int row) const;
private:
    struct Packet { QDateTime at; int sent, received; };
    struct Target {
        QString address, error;
        bool enabled = true, seenSuccess = false, episode = false;
        QDateTime recoveryStart, lastSuccess;
        int recoverySuccesses = 0;
        double latency = -1;
        QString status = QStringLiteral("Waiting");
        QVector<Packet> packets;
        QVector<QDateTime> outages;
    };
    void failure(Target &target, const QDateTime &now, bool physical);
    std::array<Target, 2> m_targets;
    qint64 m_recoveryMs;
    bool m_seenLink = false, m_linkUp = false;
    bool m_inventoryKnown = true;
    QString m_inventoryError;
};
