#pragma once
#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QVector>

struct VpnReading {
    QString itemKey, displayName, addresses, provider, entryKind;
    QString statusText, statusTone, detail;
    bool connected = false;
};
struct VpnSnapshot {
    quint64 sequence = 0;
    QDateTime observedAtUtc;
    QVector<VpnReading> readings;
    QString summary, detail;
};
Q_DECLARE_METATYPE(VpnSnapshot)

struct VpnSourceResult {
    bool available = false;
    QVector<VpnReading> readings;
    QString detail;
};
struct VpnConfig {
    bool enabled = true;
    bool enableNetworkManager = true;
    int intervalMs = 10000;
    int deadlineMs = 2000;
    QString tailscaleExecutable; // Empty discovers the current user's PATH.
};
