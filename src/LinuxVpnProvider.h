#pragma once
#include "VpnSnapshot.h"
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QVariantList>
#include <functional>
class QProcess;
class QTimer;
class QDBusPendingCallWatcher;
class QDBusMessage;

class LinuxVpnProvider final : public QObject {
    Q_OBJECT
public:
    static constexpr int maximumOutput = 1024 * 1024;
    explicit LinuxVpnProvider(VpnConfig config = {}, QObject *parent = nullptr);
    ~LinuxVpnProvider() override;
    static VpnSourceResult parseTailscale(const QByteArray &json);
    static VpnSourceResult parseNetworkManager(const QVariantList &connections);
public slots:
    void start();
    void stop();
    void refresh();
signals:
    void snapshotReady(const VpnSnapshot &snapshot);
private:
    void finishTailscale(const VpnSourceResult &result);
    void readOutput(QProcess *process);
    void beginNetworkManager();
    void callNm(const QString &path, const QString &method, const QVariantList &arguments,
                std::function<void(const QDBusMessage &)> completion);
    void finishNetworkManager();
    void publish();
    VpnConfig m_config;
    QPointer<QProcess> m_process;
    QTimer *m_timer = nullptr, *m_deadline = nullptr;
    QSet<QDBusPendingCallWatcher *> m_watchers;
    QByteArray m_stdout, m_stderr;
    VpnSourceResult m_tailscale, m_nm;
    QVariantList m_nmConnections;
    QString m_nmError;
    int m_nmPending = 0, m_nmCalls = 0;
    quint64 m_sequence = 0, m_round = 0;
    bool m_running = false, m_busy = false, m_tsDone = false, m_nmDone = false, m_oversized = false;
};
