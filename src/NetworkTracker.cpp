#include "NetworkTracker.h"
#include <QHostAddress>
#include <QRegularExpression>
#include <QLocale>
#include <linux/rtnetlink.h>
#include <linux/if.h>
#include <cstring>
#include <cmath>
#include <limits>

namespace {
const QString green = QStringLiteral("#78e3b4"), yellow = QStringLiteral("#ffd18c"),
    red = QStringLiteral("#ff8e9e"), neutral = QStringLiteral("#98aebe");
bool decimal(const QByteArray &text, quint64 &number, int base = 10)
{
    if (text.isEmpty()) return false;
    for (const char c : text) {
        if (!((c >= '0' && c <= '9') || (base == 16 && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))))) return false;
    }
    bool ok = false; number = text.toULongLong(&ok, base); return ok;
}
}

LinuxNetwork::Route LinuxNetwork::defaultRoute(const QByteArray &contents)
{
    Route best;
    for (const auto &line : contents.split('\n')) {
        const auto fields = line.simplified().split(' ');
        if (fields.size() < 11 || fields[1] != "00000000" || fields[7] != "00000000") continue;
        quint64 gateway = 0, flags = 0, metric = 0;
        if (!decimal(fields[2], gateway, 16) || gateway > 0xffffffffULL
            || !decimal(fields[3], flags, 16) || !(flags & 1) || (flags & 0x200) || (gateway != 0 && !(flags & 2))
            || !decimal(fields[6], metric)) continue;
        if (!best.interfaceName.isEmpty() && metric >= best.metric) continue;
        best.interfaceName = QString::fromUtf8(fields[0]); best.metric = metric;
        best.gateway = gateway == 0 ? QString() : QStringLiteral("%1.%2.%3.%4").arg(gateway & 255).arg((gateway >> 8) & 255)
            .arg((gateway >> 16) & 255).arg((gateway >> 24) & 255);
    }
    return best;
}

bool LinuxNetwork::validTarget(const QString &target)
{
    QHostAddress address;
    return target.size() <= 128 && address.setAddress(target) && !address.isNull()
        && !address.isMulticast() && address != QHostAddress::Broadcast
        && address != QHostAddress::Any && address != QHostAddress::AnyIPv4 && address != QHostAddress::AnyIPv6;
}

LinuxNetwork::Route LinuxNetwork::defaultIpv6Route(const QByteArray &contents)
{
    Route best;
    for (const auto &line : contents.split('\n')) {
        const auto fields = line.simplified().split(' ');
        if (fields.size() != 10 || fields[0] != QByteArray(32, '0') || fields[1] != "00"
            || fields[2] != QByteArray(32, '0') || fields[3] != "00") continue;
        quint64 metric = 0, flags = 0;
        if (!decimal(fields[5], metric, 16) || !decimal(fields[8], flags, 16) || !(flags & 1) || (flags & 0x200)) continue;
        if (!best.interfaceName.isEmpty() && metric >= best.metric) continue;
        if (fields[4].size() != 32) continue;
        QString address;
        for (int i = 0; i < 8; ++i) { if (i) address += ':'; address += QString::fromLatin1(fields[4].mid(i * 4, 4)); }
        QHostAddress gateway;
        if (!gateway.setAddress(address) || gateway.isMulticast()) continue;
        best.interfaceName = QString::fromUtf8(fields[9]); best.metric = metric;
        if (!gateway.isNull() && gateway != QHostAddress::AnyIPv6) {
            const auto bytes = gateway.toIPv6Address();
            if (bytes[0] == 0xfe && (bytes[1] & 0xc0) == 0x80) gateway.setScopeId(best.interfaceName);
            best.gateway = gateway.toString();
        } else best.gateway.clear();
    }
    return best;
}

NetworkProbeResult LinuxNetwork::parsePing(const QByteArray &output, int exitCode)
{
    NetworkProbeResult result;
    if (output.size() > 16384 || (exitCode != 0 && exitCode != 1)) {
        result.error = QStringLiteral("ICMP check unavailable (tool or permission error)"); return result;
    }
    const QString text = QString::fromLatin1(output);
    const auto counts = QRegularExpression(QStringLiteral("(\\d+) packets transmitted, (\\d+)(?: packets)? received")).match(text);
    if (!counts.hasMatch()) { result.error = QStringLiteral("ICMP tool did not report usable packet counts"); return result; }
    bool sentOk = false, receivedOk = false;
    result.sent = counts.captured(1).toInt(&sentOk); result.received = counts.captured(2).toInt(&receivedOk);
    if (!sentOk || !receivedOk || result.sent != 1 || result.received < 0 || result.received > result.sent) {
        result.sent = result.received = 0; result.error = QStringLiteral("Invalid ICMP packet counts"); return result;
    }
    if (result.received > 0) {
        const auto timing = QRegularExpression(QStringLiteral("(?:rtt|round-trip)[^=]*=\\s*[0-9.]+/([0-9.]+)/")).match(text);
        bool ok = false; const double latency = timing.captured(1).toDouble(&ok);
        if (!timing.hasMatch() || !ok || !std::isfinite(latency) || latency < 0 || latency > 60000) {
            result.error = QStringLiteral("ICMP reply did not include usable round-trip timing"); return result;
        }
        result.latencyMs = latency;
    }
    result.available = true;
    return result;
}

QVector<QPair<int, bool>> LinuxNetwork::linkEvents(const QByteArray &datagram)
{
    QVector<QPair<int, bool>> events;
    qsizetype offset = 0;
    while (offset + qsizetype(sizeof(nlmsghdr)) <= datagram.size()) {
        nlmsghdr header; std::memcpy(&header, datagram.constData() + offset, sizeof header);
        if (header.nlmsg_len < sizeof(nlmsghdr) || header.nlmsg_len > quint64(datagram.size() - offset)) break;
        if ((header.nlmsg_type == RTM_NEWLINK || header.nlmsg_type == RTM_DELLINK)
            && header.nlmsg_len >= NLMSG_LENGTH(sizeof(ifinfomsg))) {
            ifinfomsg message; std::memcpy(&message, datagram.constData() + offset + NLMSG_HDRLEN, sizeof message);
            if (message.ifi_index > 0) events.append({message.ifi_index, header.nlmsg_type != RTM_DELLINK
                && (message.ifi_flags & IFF_UP) && (message.ifi_flags & IFF_RUNNING)});
        }
        offset += NLMSG_ALIGN(header.nlmsg_len);
    }
    return events;
}

NetworkTracker::NetworkTracker(qint64 recoveryMs) : m_recoveryMs(qMax<qint64>(0, recoveryMs)) {}
void NetworkTracker::configure(const QString &internetTarget, bool internetEnabled)
{
    m_targets[1].address = internetTarget; m_targets[1].enabled = internetEnabled;
}
void NetworkTracker::inventory(const NetworkInventory &inventory, const QDateTime &now)
{
    if (!inventory.error.isEmpty()) {
        m_inventoryKnown = false; m_inventoryError = inventory.error;
        for (auto &target : m_targets) { target.latency = -1; target.recoveryStart = {}; target.recoverySuccesses = 0; }
        return;
    }
    if (!m_inventoryKnown) for (auto &target : m_targets) target.status = QStringLiteral("Checking");
    m_inventoryKnown = true; m_inventoryError.clear();
    if ((!inventory.gateway.isEmpty() || inventory.defaultLinkUp) && inventory.gateway != m_targets[0].address) {
        m_targets[0] = {}; m_targets[0].address = inventory.gateway;
    }
    link(inventory.defaultLinkUp, now);
}
void NetworkTracker::failure(Target &target, const QDateTime &now, bool physical)
{
    if (!target.episode && (target.seenSuccess || physical)) {
        target.outages.append(now); target.episode = true;
    }
    target.recoveryStart = {}; target.recoverySuccesses = 0; target.latency = -1;
}
void NetworkTracker::link(bool up, const QDateTime &now)
{
    const bool fell = m_seenLink && m_linkUp && !up;
    m_seenLink = true; m_linkUp = up;
    for (auto &target : m_targets) {
        if (!target.enabled || target.address.isEmpty()) continue;
        if (!up) {
            failure(target, now, fell); target.status = QStringLiteral("Link down");
        } else if (target.status == QStringLiteral("Link down") || target.status == QStringLiteral("Waiting")) {
            target.status = QStringLiteral("Checking");
        }
    }
}
void NetworkTracker::probe(int row, const NetworkProbeResult &result, const QDateTime &now)
{
    if (row < 0 || row > 1) return;
    auto &target = m_targets[static_cast<std::size_t>(row)];
    if (!target.enabled || !canProbe() || target.address.isEmpty()) return;
    if (!result.available || result.sent != 1 || result.received < 0 || result.received > result.sent
        || (result.received && (!std::isfinite(result.latencyMs) || result.latencyMs < 0 || result.latencyMs > 60000))) {
        target.status = QStringLiteral("Unavailable"); target.error = result.error;
        target.latency = -1; target.recoveryStart = {}; target.recoverySuccesses = 0;
        return; // Capability failures are not packet loss or outages.
    }
    target.packets.append({now, result.sent, result.received}); target.error.clear();
    if (!result.received) {
        failure(target, now, false); target.status = QStringLiteral("Unreachable"); return;
    }
    target.seenSuccess = true; target.lastSuccess = now; target.latency = result.latencyMs;
    if (target.episode) {
        if (!target.recoveryStart.isValid()) target.recoveryStart = now;
        ++target.recoverySuccesses;
        if (target.recoverySuccesses >= 2 && target.recoveryStart.msecsTo(now) >= m_recoveryMs) {
            target.episode = false; target.recoveryStart = {}; target.recoverySuccesses = 0;
        }
    }
    target.status = target.episode ? QStringLiteral("Recovering") : QStringLiteral("Reachable");
}
QString NetworkTracker::target(int row) const { return m_targets[static_cast<std::size_t>(row)].address; }
bool NetworkTracker::enabled(int row) const { return m_targets[static_cast<std::size_t>(row)].enabled; }

QVector<NetworkHealthReading> NetworkTracker::readings(const QDateTime &now)
{
    QVector<NetworkHealthReading> result;
    for (int row = 0; row < 2; ++row) {
        auto &state = m_targets[static_cast<std::size_t>(row)];
        while (!state.packets.isEmpty() && state.packets.first().at.msecsTo(now) > 300000) state.packets.removeFirst();
        while (!state.outages.isEmpty() && state.outages.first().msecsTo(now) > 3600000) state.outages.removeFirst();
        NetworkHealthReading reading;
        reading.itemKey = row == 0 ? QStringLiteral("local") : QStringLiteral("internet");
        reading.displayName = row == 0 ? QStringLiteral("LOCAL") : QStringLiteral("INTERNET");
        reading.target = state.address.isEmpty() ? QStringLiteral("No gateway target") : state.address;
        reading.statusText = !state.enabled ? QStringLiteral("Disabled") : !m_inventoryKnown || state.address.isEmpty() ? QStringLiteral("Unavailable") : state.status;
        reading.statusTone = reading.statusText == QStringLiteral("Reachable") ? green
            : reading.statusText == QStringLiteral("Recovering") ? yellow
            : (reading.statusText == QStringLiteral("Link down") || reading.statusText == QStringLiteral("Unreachable")) ? red : neutral;
        reading.latencyText = reading.lossText = QStringLiteral("N/A");
        reading.latencyTone = reading.lossTone = neutral;
        if (state.enabled && canProbe() && state.latency >= 0) {
            const double good = row == 0 ? 20 : 100, slow = row == 0 ? 100 : 250;
            const QString level = state.latency <= good ? QStringLiteral("Good") : state.latency <= slow ? QStringLiteral("Slow") : QStringLiteral("High");
            reading.latencyText = QStringLiteral("%1 ms · %2").arg(state.latency, 0, 'f', 1).arg(level);
            reading.latencyTone = state.latency <= good ? green : state.latency <= slow ? yellow : red;
        }
        qint64 sent = 0, received = 0;
        for (const auto &packet : state.packets) { sent += packet.sent; received += packet.received; }
        if (state.enabled && canProbe() && (state.status == QStringLiteral("Reachable")
            || state.status == QStringLiteral("Recovering") || state.status == QStringLiteral("Unreachable")) && sent > 0) {
            const double loss = 100.0 * (sent - received) / sent;
            reading.lossText = QStringLiteral("%1%").arg(loss, 0, 'f', 1);
            reading.lossTone = loss == 0 ? green : loss <= 5 ? yellow : red;
        }
        reading.disconnectsText = QString::number(state.outages.size());
        reading.lastSuccessText = state.lastSuccess.isValid() ? QLocale().toString(state.lastSuccess.toLocalTime(), QStringLiteral("yyyy-MM-dd HH:mm:ss")) : QStringLiteral("Never");
        reading.detail = !state.enabled ? QStringLiteral("Internet checks disabled in user settings")
            : !m_inventoryKnown ? m_inventoryError
            : state.address.isEmpty() ? QStringLiteral("No usable default gateway target reported")
            : !state.error.isEmpty() ? state.error
            : QStringLiteral("%1 ICMP packets in 5m; %2 outage episodes in 1h. Recovery: two successes at least %3 s apart.")
                .arg(sent).arg(state.outages.size()).arg(m_recoveryMs / 1000.0, 0, 'f', 1);
        if (!state.outages.isEmpty()) reading.detail += QStringLiteral(" Last disconnect: %1.")
            .arg(QLocale().toString(state.outages.last().toLocalTime().time(), QStringLiteral("HH:mm:ss")));
        result.append(reading);
    }
    return result;
}
