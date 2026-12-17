#pragma once
#include <QDateTime>
#include <QMetaType>
#include <QStringList>
#include <QVector>

struct NetworkInterfaceReading {
    QString itemKey, displayName, addresses, detail;
    int index = 0;
    bool up = false;
    bool available = true;
};
struct NetworkInventory {
    QVector<NetworkInterfaceReading> interfaces;
    QString gateway;
    int defaultIndex = 0;
    bool defaultLinkUp = false;
    QString error;
};
struct NetworkProbeResult {
    bool available = false; // A real, parsed ICMP transmission result.
    int sent = 0, received = 0;
    double latencyMs = -1;
    QString error;
};
struct NetworkHealthReading {
    QString itemKey, displayName, target, statusText, statusTone;
    QString latencyText, latencyTone, lossText, lossTone;
    QString disconnectsText, lastSuccessText, detail;
};
struct NetworkSnapshot {
    quint64 sequence = 0;
    QDateTime collectedAtUtc;
    QVector<NetworkInterfaceReading> interfaces;
    QVector<NetworkHealthReading> health;
    QString summary;
    int defaultIndex = 0;
};
Q_DECLARE_METATYPE(NetworkSnapshot)

struct NetworkConfig {
    bool loadUserSettings = true;
    bool internetEnabled = true;
    QString internetTarget = QStringLiteral("1.1.1.1");
    int inventoryIntervalMs = 1000;
    int probeIntervalMs = 5000;
    qint64 recoveryMs = 5000;
    bool enableNetlink = true;
    QString pingExecutable; // Empty discovers ping automatically.
    QString routePath = QStringLiteral("/proc/net/route");
};
