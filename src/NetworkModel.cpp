#include "NetworkModel.h"
#include <QLocale>
#include <QSet>
#include <QHostAddress>

namespace {
NetworkHealthReading placeholder(const QString &key, const QString &reason) {
    NetworkHealthReading r; r.itemKey = key; r.displayName = key.toUpper(); r.target = QStringLiteral("Not checked");
    r.statusText = QStringLiteral("Unavailable"); r.statusTone = r.latencyTone = r.lossTone = QStringLiteral("#98aebe");
    r.latencyText = r.lossText = QStringLiteral("N/A"); r.disconnectsText = QStringLiteral("0"); r.lastSuccessText = QStringLiteral("Never"); r.detail = reason; return r;
}
}
NetworkRows::NetworkRows(bool health, QObject *parent) : QAbstractListModel(parent), m_health(health)
{
    if (health) m_readings = {placeholder(QStringLiteral("local"), QStringLiteral("Waiting for first network check")),
                             placeholder(QStringLiteral("internet"), QStringLiteral("Waiting for first network check"))};
}
int NetworkRows::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_health ? m_readings.size() : m_interfaces.size(); }
QVariant NetworkRows::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.column() != 0 || index.row() < 0 || index.row() >= rowCount()) return {};
    if (!m_health) {
        const auto &r = m_interfaces[index.row()];
        switch (role) {
        case ItemKeyRole: return r.itemKey; case DisplayNameRole: return r.displayName; case AddressesRole: return r.addresses;
        case DetailRole: return r.detail; case StatusTextRole: return !r.available ? QStringLiteral("Unavailable") : r.up ? QStringLiteral("Link up") : QStringLiteral("Down");
        case StatusToneRole: return r.available && r.up ? QStringLiteral("#78e3b4") : QStringLiteral("#98aebe"); default: return {};
        }
    }
    const auto &r = m_readings[index.row()];
    switch (role) {
    case ItemKeyRole: return r.itemKey; case DisplayNameRole: return r.displayName; case DetailRole: return r.detail;
    case StatusTextRole: return r.statusText; case StatusToneRole: return r.statusTone; case TargetRole: return r.target;
    case LatencyTextRole: return r.latencyText; case LatencyToneRole: return r.latencyTone; case LossTextRole: return r.lossText;
    case LossToneRole: return r.lossTone; case DisconnectsTextRole: return r.disconnectsText; case LastSuccessTextRole: return r.lastSuccessText;
    default: return {};
    }
}
QHash<int, QByteArray> NetworkRows::roleNames() const
{
    return {{ItemKeyRole,"itemKey"},{DisplayNameRole,"displayName"},{AddressesRole,"addresses"},{DetailRole,"detail"},
            {StatusTextRole,"statusText"},{StatusToneRole,"statusTone"},{TargetRole,"target"},{LatencyTextRole,"latencyText"},
            {LatencyToneRole,"latencyTone"},{LossTextRole,"lossText"},{LossToneRole,"lossTone"},
            {DisconnectsTextRole,"disconnectsText"},{LastSuccessTextRole,"lastSuccessText"}};
}
void NetworkRows::setInterfaces(const QVector<NetworkInterfaceReading> &interfaces)
{
    QSet<QString> incoming;
    for (const auto &r : interfaces) if (!r.itemKey.isEmpty()) incoming.insert(r.itemKey);
    for (int i = m_interfaces.size() - 1; i >= 0; --i) if (!incoming.contains(m_interfaces[i].itemKey)) {
        beginRemoveRows({}, i, i); m_interfaces.removeAt(i); endRemoveRows();
    }
    int position = 0;
    for (const auto &r : interfaces) {
        if (r.itemKey.isEmpty() || position >= 64) continue;
        int current = -1;
        for (int i = position; i < m_interfaces.size(); ++i) if (m_interfaces[i].itemKey == r.itemKey) { current = i; break; }
        if (current < 0) {
            // Ignore duplicate identities rather than introducing duplicate interface entries.
            bool duplicate = false; for (int i = 0; i < position; ++i) duplicate |= m_interfaces[i].itemKey == r.itemKey;
            if (duplicate) continue;
            beginInsertRows({}, position, position); m_interfaces.insert(position, r); endInsertRows();
        } else {
            if (current != position) { beginMoveRows({}, current, current, {}, position); m_interfaces.move(current, position); endMoveRows(); }
            m_interfaces[position] = r; emit dataChanged(index(position), index(position));
        }
        ++position;
    }
}
void NetworkRows::setHealth(const QVector<NetworkHealthReading> &health)
{
    if (health.size() != 2 || health[0].itemKey != QStringLiteral("local") || health[1].itemKey != QStringLiteral("internet")) return;
    m_readings = health; emit dataChanged(index(0), index(1));
}
void NetworkRows::invalidateInterfaces(const QString &reason)
{
    if (m_interfaces.isEmpty()) return;
    for (auto &r : m_interfaces) { r.available = false; r.addresses = QStringLiteral("Unavailable"); r.detail = reason; }
    emit dataChanged(index(0), index(m_interfaces.size() - 1));
}
NetworkModel::NetworkModel(QObject *parent) : QObject(parent), m_interfaces(false, this), m_health(true, this), m_vpn(this) {}
QString NetworkModel::summary() const { return m_stale ? QStringLiteral("Network readings are stale") : m_summary.isEmpty() ? QStringLiteral("Network monitoring inactive") : m_summary; }
QString NetworkModel::lastUpdatedText() const { return hasSnapshot() ? QStringLiteral("Last inventory: %1").arg(QLocale().toString(m_lastCheck.toLocalTime().time(), QStringLiteral("HH:mm:ss"))) : QStringLiteral("Waiting for first network check"); }
void NetworkModel::applySnapshot(const NetworkSnapshot &snapshot)
{
    if (snapshot.sequence <= m_sequence || !snapshot.collectedAtUtc.isValid() || snapshot.interfaces.size() > 64) return;
    if (!snapshot.health.isEmpty()) {
        if (snapshot.health.size() != 2 || snapshot.health[0].itemKey != QStringLiteral("local") || snapshot.health[1].itemKey != QStringLiteral("internet")) return;
        for (const auto &r : snapshot.health) if (r.displayName.isEmpty() || r.target.isEmpty() || r.statusText.isEmpty()
            || r.statusTone.isEmpty() || r.latencyText.isEmpty() || r.lossText.isEmpty() || r.disconnectsText.isEmpty() || r.lastSuccessText.isEmpty()) return;
    }
    QSet<QString> ids;
    for (const auto &r : snapshot.interfaces) {
        if (r.itemKey.isEmpty() || r.displayName.isEmpty() || ids.contains(r.itemKey)) return;
        ids.insert(r.itemKey);
    }
    const auto age = snapshot.collectedAtUtc.msecsTo(QDateTime::currentDateTimeUtc());
    if (age > staleAfterMs || age < -1000) return;
    m_sequence = snapshot.sequence; m_lastCheck = snapshot.collectedAtUtc.toUTC(); m_summary = snapshot.summary; m_stale = false;
    m_primaryAddressText = QStringLiteral("Unavailable");
    QString ipv6;
    if (snapshot.defaultIndex > 0) for (const auto &r : snapshot.interfaces) {
        if (r.index != snapshot.defaultIndex || !r.available || !r.up) continue;
        for (const auto &value : r.addresses.split(QStringLiteral(" · "))) {
            QHostAddress address;
            if (!address.setAddress(value) || address.isNull() || address.isLoopback() || address.isMulticast()
                || address.isLinkLocal() || address == QHostAddress::AnyIPv4 || address == QHostAddress::AnyIPv6 || address == QHostAddress::Broadcast) continue;
            if (address.protocol() == QAbstractSocket::IPv4Protocol) { m_primaryAddressText = address.toString(); break; }
            if (address.protocol() == QAbstractSocket::IPv6Protocol && address.isGlobal() && ipv6.isEmpty()) ipv6 = address.toString();
        }
        if (m_primaryAddressText != QStringLiteral("Unavailable")) break;
    }
    if (m_primaryAddressText == QStringLiteral("Unavailable") && !ipv6.isEmpty()) m_primaryAddressText = ipv6;
    m_interfaces.setInterfaces(snapshot.interfaces); if (!snapshot.health.isEmpty()) m_health.setHealth(snapshot.health); emit stateChanged();
}
void NetworkModel::unavailable(const QString &reason)
{
    m_primaryAddressText = QStringLiteral("Unavailable");
    // Preserve the two target rows; stale data must not look like current success.
    QVector<NetworkHealthReading> health;
    for (int i = 0; i < 2; ++i) {
        auto r = placeholder(i == 0 ? QStringLiteral("local") : QStringLiteral("internet"), reason);
        r.target = m_health.data(m_health.index(i), NetworkRows::TargetRole).toString();
        r.disconnectsText = m_health.data(m_health.index(i), NetworkRows::DisconnectsTextRole).toString();
        r.lastSuccessText = m_health.data(m_health.index(i), NetworkRows::LastSuccessTextRole).toString(); health.append(r);
    }
    m_health.setHealth(health);
    m_interfaces.invalidateInterfaces(reason); // Preserve identity without claiming physical link down.
}
void NetworkModel::checkStale(const QDateTime &now)
{
    m_vpn.checkStale(now);
    if (m_stale || !hasSnapshot() || !now.isValid()) return;
    const auto age = m_lastCheck.msecsTo(now); if (age <= staleAfterMs && age >= -1000) return;
    m_stale = true; unavailable(QStringLiteral("No fresh network inventory")); emit stateChanged();
}
void NetworkModel::reset() {
    m_sequence = 0; m_lastCheck = {}; m_stale = false; m_summary.clear(); m_primaryAddressText = QStringLiteral("Unavailable"); m_interfaces.setInterfaces({}); m_vpn.reset();
    m_health.setHealth({placeholder(QStringLiteral("local"), QStringLiteral("Waiting for first network check")),
                       placeholder(QStringLiteral("internet"), QStringLiteral("Waiting for first network check"))}); emit stateChanged();
}
void NetworkModel::markStopped() { m_stale = false; m_summary = QStringLiteral("Network monitoring stopped"); unavailable(m_summary); m_vpn.markStopped(); emit stateChanged(); }
