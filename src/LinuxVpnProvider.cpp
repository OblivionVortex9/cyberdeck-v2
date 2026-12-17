#include "LinuxVpnProvider.h"
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <limits>

namespace {
const QString green = QStringLiteral("#39ff88"), muted = QStringLiteral("#9bb5c8"), pink = QStringLiteral("#ff0088"), warm = QStringLiteral("#ffd35a");
QString text(const QString &value, int maximum = 256)
{
    if (value.size() > maximum) return {};
    for (QChar ch : value) if (ch.unicode() < 32 || ch.unicode() == 127) return {};
    return value.trimmed();
}
QString validAddress(const QString &value)
{
    QHostAddress address;
    if (value.size() > 128 || !address.setAddress(value) || address.isNull() || address.isLoopback()
        || address.isMulticast() || address.isLinkLocal() || address == QHostAddress::AnyIPv4
        || address == QHostAddress::AnyIPv6 || address == QHostAddress::Broadcast) return {};
    return address.toString();
}
QStringList addresses(const QJsonValue &value)
{
    QStringList result;
    for (const auto &entry : value.toArray()) {
        const QString ip = validAddress(entry.toString());
        if (!ip.isEmpty() && !result.contains(ip) && result.size() < 16) result.append(ip);
    }
    return result;
}
QString friendly(const QJsonObject &node, const QString &fallback)
{
    QString name = text(node.value(QStringLiteral("HostName")).toString());
    if (name.isEmpty()) name = text(node.value(QStringLiteral("DNSName")).toString()).section(QLatin1Char('.'), 0, 0);
    return name.isEmpty() ? fallback : name;
}
VpnSourceResult unavailable(const QString &reason) { return {false, {}, reason}; }
QVariant unwrap(QVariant value)
{
    if (value.metaType() == QMetaType::fromType<QDBusVariant>()) return value.value<QDBusVariant>().variant();
    return value;
}
QVariantMap propertyMap(const QVariant &value) { return qdbus_cast<QVariantMap>(unwrap(value)); }
QVariantList addressData(const QVariant &value)
{
    const QVariant unwrapped = unwrap(value);
    if (unwrapped.metaType() != QMetaType::fromType<QDBusArgument>()) return unwrapped.toList();
    const QDBusArgument argument = unwrapped.value<QDBusArgument>();
    QVariantList rows; argument.beginArray();
    while (!argument.atEnd() && rows.size() < 64) { QVariantMap row; argument >> row; rows.append(row); }
    argument.endArray(); return rows;
}
QString objectPath(const QVariant &value)
{
    const QVariant unwrapped = unwrap(value);
    return unwrapped.metaType() == QMetaType::fromType<QDBusObjectPath>() ? unwrapped.value<QDBusObjectPath>().path() : QString();
}
}

LinuxVpnProvider::LinuxVpnProvider(VpnConfig config, QObject *parent) : QObject(parent), m_config(std::move(config))
{
    m_config.deadlineMs = qBound(20, m_config.deadlineMs, 2000);
    qRegisterMetaType<VpnSnapshot>();
}
LinuxVpnProvider::~LinuxVpnProvider() { stop(); }

VpnSourceResult LinuxVpnProvider::parseTailscale(const QByteArray &json)
{
    if (json.size() > maximumOutput) return unavailable(QStringLiteral("Tailscale output exceeds supported size"));
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) return unavailable(QStringLiteral("Tailscale returned malformed JSON"));
    const auto root = document.object();
    const QString state = text(root.value(QStringLiteral("BackendState")).toString(), 64);
    if (state.isEmpty()) return unavailable(QStringLiteral("Tailscale backend state was not reported"));
    if ((root.contains(QStringLiteral("Self")) && !root.value(QStringLiteral("Self")).isObject() && !root.value(QStringLiteral("Self")).isNull())
        || (state == QStringLiteral("Running") && !root.value(QStringLiteral("Self")).isObject()))
        return unavailable(QStringLiteral("Tailscale local-node inventory is unavailable or malformed"));
    const auto self = root.value(QStringLiteral("Self")).toObject();
    const QString selfId = text(self.value(QStringLiteral("ID")).toString());
    const auto selfIps = addresses(self.value(QStringLiteral("TailscaleIPs")));
    VpnReading local;
    local.itemKey = selfId.isEmpty() ? QStringLiteral("tailscale:self") : QStringLiteral("tailscale:node:") + selfId;
    local.displayName = friendly(self, QStringLiteral("Local Tailscale connection"));
    local.addresses = selfIps.join(QStringLiteral(" · ")); local.provider = QStringLiteral("Tailscale"); local.entryKind = QStringLiteral("self");
    local.statusText = QStringLiteral("Unknown"); local.statusTone = muted;
    local.detail = QStringLiteral("Backend: %1. Online is provider-reported control-plane presence, not an ICMP test.").arg(state);
    if (state == QStringLiteral("Stopped")) local.statusText = QStringLiteral("Not running");
    else if (state == QStringLiteral("NeedsLogin")) { local.statusText = QStringLiteral("Login required"); local.statusTone = warm; }
    else if (state == QStringLiteral("NeedsMachineAuth")) { local.statusText = QStringLiteral("Approval required"); local.statusTone = warm; }
    else if (state == QStringLiteral("Starting")) { local.statusText = QStringLiteral("Starting"); local.statusTone = warm; }
    else if (state == QStringLiteral("Running") && self.value(QStringLiteral("Online")).isBool()) {
        local.connected = self.value(QStringLiteral("Online")).toBool();
        local.statusText = local.connected ? QStringLiteral("Online") : QStringLiteral("Offline"); local.statusTone = local.connected ? green : pink;
    }
    VpnSourceResult result{true, {local}, QStringLiteral("Tailscale backend: %1").arg(state)};
    if (state != QStringLiteral("Running")) return result; // Never publish retained peers as live after stopping.
    if (root.contains(QStringLiteral("Peer")) && !root.value(QStringLiteral("Peer")).isObject() && !root.value(QStringLiteral("Peer")).isNull())
        return unavailable(QStringLiteral("Tailscale peer inventory is malformed"));
    const auto peers = root.value(QStringLiteral("Peer")).toObject();
    if (peers.size() > 2048) return unavailable(QStringLiteral("Tailscale peer inventory exceeds supported count"));
    QSet<QString> identities{local.itemKey};
    int omitted = 0;
    for (auto it = peers.constBegin(); it != peers.constEnd(); ++it) {
        if (!it.value().isObject()) continue;
        const auto node = it.value().toObject();
        const QString id = text(node.value(QStringLiteral("ID")).toString());
        const auto ips = addresses(node.value(QStringLiteral("TailscaleIPs")));
        bool selfAddress = false; for (const auto &ip : ips) selfAddress |= selfIps.contains(ip);
        if ((!selfId.isEmpty() && id == selfId) || selfAddress) continue;
        QString identity = id.isEmpty() ? text(it.key(), 512) : id;
        if (identity.isEmpty()) continue;
        identity = (id.isEmpty() ? QStringLiteral("tailscale:key:") : QStringLiteral("tailscale:node:")) + identity;
        if (identities.contains(identity)) continue;
        identities.insert(identity);
        if (result.readings.size() >= 224) { ++omitted; continue; }
        VpnReading peer;
        peer.itemKey = identity; peer.displayName = friendly(node, QStringLiteral("Tailscale peer")); peer.addresses = ips.join(QStringLiteral(" · "));
        peer.provider = QStringLiteral("Tailscale"); peer.entryKind = QStringLiteral("peer"); peer.statusText = QStringLiteral("Unknown"); peer.statusTone = muted;
        if (node.value(QStringLiteral("Online")).isBool()) {
            peer.connected = node.value(QStringLiteral("Online")).toBool(); peer.statusText = peer.connected ? QStringLiteral("Online") : QStringLiteral("Offline"); peer.statusTone = peer.connected ? green : pink;
        }
        peer.detail = QStringLiteral("Tailscale-reported peer presence. Recent traffic is not used as an online test.");
        result.readings.append(peer);
    }
    if (omitted) result.detail += QStringLiteral(" · %1 additional peers omitted by the safety limit").arg(omitted);
    return result;
}

VpnSourceResult LinuxVpnProvider::parseNetworkManager(const QVariantList &connections)
{
    VpnSourceResult result{true, {}, QStringLiteral("NetworkManager active VPN metadata; generic interfaces are available in the raw inventory")};
    QSet<QString> ids;
    for (const auto &entry : connections.mid(0, 32)) {
        const auto map = entry.toMap();
        const QString type = text(unwrap(map.value(QStringLiteral("Type"))).toString(), 64);
        const auto vpn = unwrap(map.value(QStringLiteral("Vpn")));
        if (type == QStringLiteral("tun") || (type != QStringLiteral("vpn") && type != QStringLiteral("wireguard")
            && !(vpn.metaType().id() == QMetaType::Bool && vpn.toBool()))) continue;
        QString id = text(unwrap(map.value(QStringLiteral("Uuid"))).toString());
        if (id.isEmpty()) id = text(map.value(QStringLiteral("_path")).toString(), 512);
        if (id.isEmpty() || ids.contains(id)) continue;
        ids.insert(id);
        VpnReading row; row.itemKey = QStringLiteral("nm:") + id; row.provider = QStringLiteral("NetworkManager"); row.entryKind = QStringLiteral("connection");
        row.displayName = text(unwrap(map.value(QStringLiteral("Id"))).toString());
        if (row.displayName.isEmpty()) row.displayName = type == "wireguard" ? QStringLiteral("WireGuard connection") : QStringLiteral("VPN connection");
        const auto state = unwrap(map.value(QStringLiteral("State")));
        const bool numeric = state.metaType().id() == QMetaType::UInt || state.metaType().id() == QMetaType::Int;
        const uint number = numeric ? state.toUInt() : 0;
        row.connected = number == 2;
        row.statusText = number == 2 ? QStringLiteral("Activated") : number == 1 ? QStringLiteral("Connecting")
                       : number == 3 ? QStringLiteral("Disconnecting") : number == 4 ? QStringLiteral("Deactivated") : QStringLiteral("Unknown");
        row.statusTone = row.connected ? green : number == 1 || number == 3 ? warm : muted;
        QStringList ips;
        if (row.connected) for (const QString &key : {QStringLiteral("Ip4AddressData"), QStringLiteral("Ip6AddressData")}) {
            for (const auto &address : addressData(map.value(key))) {
                const QString ip = validAddress(unwrap(address.toMap().value(QStringLiteral("address"))).toString());
                if (!ip.isEmpty() && !ips.contains(ip) && ips.size() < 16) ips.append(ip);
            }
        }
        row.addresses = ips.join(QStringLiteral(" · "));
        row.detail = QStringLiteral("Active profile metadata (%1). Addresses belong to this profile; NetworkManager does not provide a generic remote-peer list.").arg(type);
        result.readings.append(row);
    }
    return result;
}

void LinuxVpnProvider::start()
{
    if (m_running) return;
    m_running = true;
    if (!m_timer) {
        m_timer = new QTimer(this); connect(m_timer, &QTimer::timeout, this, &LinuxVpnProvider::refresh);
        m_deadline = new QTimer(this); m_deadline->setSingleShot(true);
        connect(m_deadline, &QTimer::timeout, this, [this] {
            if (!m_running || !m_busy) return;
            if (!m_tsDone) { if (m_process) m_process->kill(); finishTailscale(unavailable(QStringLiteral("Tailscale status timed out"))); }
            if (!m_nmDone) { m_nmError = QStringLiteral("NetworkManager metadata timed out"); finishNetworkManager(); }
        });
    }
    m_timer->setInterval(qMax(100, m_config.intervalMs));
    refresh(); if (m_config.enabled) m_timer->start();
}
void LinuxVpnProvider::stop()
{
    m_running = false; m_busy = false; ++m_round;
    if (m_timer) m_timer->stop(); if (m_deadline) m_deadline->stop();
    if (m_process) { m_process->disconnect(this); m_process->kill(); m_process->waitForFinished(1000); delete m_process; m_process = nullptr; }
    const auto watchers = m_watchers; m_watchers.clear(); for (auto *watcher : watchers) delete watcher;
}
void LinuxVpnProvider::refresh()
{
    if (!m_running || m_busy || m_process) return;
    m_busy = true; ++m_round; m_tsDone = m_nmDone = false; m_stdout.clear(); m_stderr.clear(); m_oversized = false;
    m_nmConnections.clear(); m_nmError.clear(); m_nmPending = m_nmCalls = 0;
    if (!m_config.enabled) {
        m_tailscale = unavailable(QStringLiteral("VPN discovery disabled")); m_nm = m_tailscale; m_tsDone = m_nmDone = true; publish(); return;
    }
    m_deadline->start(qMax(20, m_config.deadlineMs));
    const QString executable = m_config.tailscaleExecutable.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("tailscale")) : m_config.tailscaleExecutable;
    if (executable.isEmpty()) finishTailscale(unavailable(QStringLiteral("Tailscale CLI is not installed or not in PATH")));
    else {
        const auto round = m_round;
        auto *process = new QProcess(this); m_process = process;
        connect(process, &QProcess::readyReadStandardOutput, this, [this, process, round] {
            if (!m_running || round != m_round) return;
            readOutput(process);
        });
        connect(process, &QProcess::readyReadStandardError, this, [this, process, round] {
            if (!m_running || round != m_round) return;
            readOutput(process);
        });
        connect(process, &QProcess::errorOccurred, this, [this, process, round](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart) return;
            if (m_running && round == m_round) finishTailscale(unavailable(QStringLiteral("Tailscale status could not start")));
            if (m_process == process) m_process = nullptr; process->deleteLater();
        });
        connect(process, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), this, [this, process, round](int code, QProcess::ExitStatus status) {
            if (m_running && round == m_round && !m_tsDone) {
                readOutput(process);
                auto result = m_oversized || m_stdout.size() > maximumOutput ? unavailable(QStringLiteral("Tailscale output exceeds supported size"))
                            : status != QProcess::NormalExit ? unavailable(QStringLiteral("Tailscale status process failed")) : parseTailscale(m_stdout);
                if (code != 0 && status == QProcess::NormalExit && !m_oversized) {
                    const QString state = QJsonDocument::fromJson(m_stdout).object().value(QStringLiteral("BackendState")).toString();
                    if (state != "Stopped" && state != "NeedsLogin" && state != "NeedsMachineAuth" && state != "Starting")
                        result = unavailable(QStringLiteral("Tailscale status failed or access was denied"));
                }
                finishTailscale(result);
            }
            if (m_process == process) m_process = nullptr; process->deleteLater();
        });
        process->start(executable, {QStringLiteral("status"), QStringLiteral("--json")}, QIODevice::ReadOnly);
    }
    beginNetworkManager();
}
void LinuxVpnProvider::finishTailscale(const VpnSourceResult &result)
{
    if (m_tsDone) return;
    m_tsDone = true; m_tailscale = result; publish();
}
void LinuxVpnProvider::readOutput(QProcess *process)
{
    process->setReadChannel(QProcess::StandardOutput);
    m_stdout += process->read(qMax<qint64>(0, maximumOutput + 1 - m_stdout.size()));
    const bool outputRemaining = process->bytesAvailable() > 0;
    process->setReadChannel(QProcess::StandardError);
    m_stderr += process->read(qMax<qint64>(0, 65537 - m_stderr.size()));
    const bool errorRemaining = process->bytesAvailable() > 0;
    process->setReadChannel(QProcess::StandardOutput);
    if (m_stdout.size() > maximumOutput || m_stderr.size() > 65536 || outputRemaining || errorRemaining) {
        m_oversized = true; process->kill();
    }
}
void LinuxVpnProvider::callNm(const QString &path, const QString &method, const QVariantList &arguments,
                            std::function<void(const QDBusMessage &)> completion)
{
    if (++m_nmCalls > 128) { m_nmError = QStringLiteral("NetworkManager query limit reached"); return; }
    auto message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.NetworkManager"), path,
                                                  QStringLiteral("org.freedesktop.DBus.Properties"), method);
    // Query an existing daemon only; discovery must not activate NetworkManager.
    message.setAutoStartService(false);
    message.setArguments(arguments);
    const auto round = m_round; ++m_nmPending;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message, qMax(20,m_config.deadlineMs)), this);
    m_watchers.insert(watcher);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, round, completion = std::move(completion)] {
        if (m_running && round == m_round && !m_nmDone) {
            const auto reply = watcher->reply();
            if (reply.type() == QDBusMessage::ErrorMessage) m_nmError = QStringLiteral("NetworkManager metadata unavailable (%1)").arg(reply.errorName());
            else completion(reply);
            if (--m_nmPending == 0) finishNetworkManager();
        }
        m_watchers.remove(watcher); watcher->deleteLater();
    });
}
void LinuxVpnProvider::beginNetworkManager()
{
    if (!m_config.enableNetworkManager) { m_nmError = QStringLiteral("NetworkManager discovery disabled"); finishNetworkManager(); return; }
    if (!QDBusConnection::systemBus().isConnected()) { m_nmError = QStringLiteral("System bus unavailable for NetworkManager"); finishNetworkManager(); return; }
    callNm(QStringLiteral("/org/freedesktop/NetworkManager"), QStringLiteral("Get"),
           {QStringLiteral("org.freedesktop.NetworkManager"), QStringLiteral("ActiveConnections")}, [this](const QDBusMessage &reply) {
        if (reply.arguments().isEmpty()) { m_nmError = QStringLiteral("NetworkManager did not report active connections"); return; }
        const auto paths = qdbus_cast<QList<QDBusObjectPath>>(unwrap(reply.arguments().first()));
        if (paths.size() > 32) m_nmError = QStringLiteral("NetworkManager inventory exceeds supported connection count");
        for (const auto &path : paths.mid(0,32)) callNm(path.path(), QStringLiteral("GetAll"),
            {QStringLiteral("org.freedesktop.NetworkManager.Connection.Active")}, [this, path](const QDBusMessage &active) {
            if (active.arguments().isEmpty()) return;
            auto properties = propertyMap(active.arguments().first()); properties.insert(QStringLiteral("_path"), path.path());
            const QString type = unwrap(properties.value(QStringLiteral("Type"))).toString();
            if (type == "tun" || (type != "vpn" && type != "wireguard" && !unwrap(properties.value(QStringLiteral("Vpn"))).toBool())) return;
            const int row = m_nmConnections.size(); m_nmConnections.append(properties);
            if (unwrap(properties.value(QStringLiteral("State"))).toUInt() != 2) return;
            for (const auto &version : {QStringLiteral("4"),QStringLiteral("6")}) {
                const QString config = objectPath(properties.value(QStringLiteral("Ip") + version + QStringLiteral("Config")));
                if (config.isEmpty() || config == "/") continue;
                callNm(config, QStringLiteral("Get"), {QStringLiteral("org.freedesktop.NetworkManager.IP") + version + QStringLiteral("Config"), QStringLiteral("AddressData")},
                    [this,row,version](const QDBusMessage &ip) {
                    if (ip.arguments().isEmpty() || row >= m_nmConnections.size()) return;
                    auto map = m_nmConnections[row].toMap(); map.insert(QStringLiteral("Ip") + version + QStringLiteral("AddressData"),
                        addressData(ip.arguments().first())); m_nmConnections[row] = map;
                });
            }
        });
    });
}
void LinuxVpnProvider::finishNetworkManager()
{
    if (m_nmDone) return;
    m_nmDone = true; m_nm = m_nmError.isEmpty() ? parseNetworkManager(m_nmConnections) : unavailable(m_nmError); publish();
}
void LinuxVpnProvider::publish()
{
    if (!m_running || !m_busy || !m_tsDone || !m_nmDone || m_sequence == std::numeric_limits<quint64>::max()) return;
    m_busy = false; m_deadline->stop();
    VpnSnapshot snapshot; snapshot.sequence = ++m_sequence; snapshot.observedAtUtc = QDateTime::currentDateTimeUtc();
    snapshot.readings = m_tailscale.readings; snapshot.readings += m_nm.readings;
    int peers = 0, connections = 0;
    for (const auto &row : snapshot.readings) { if (row.entryKind == "peer") ++peers; else ++connections; }
    snapshot.summary = QStringLiteral("%1 %2 · %3 %4").arg(connections)
        .arg(connections == 1 ? QStringLiteral("VPN connection") : QStringLiteral("VPN connections"))
        .arg(peers).arg(peers == 1 ? QStringLiteral("reported peer") : QStringLiteral("reported peers"));
    snapshot.detail = m_tailscale.detail + QStringLiteral("\n") + m_nm.detail;
    emit snapshotReady(snapshot);
}
