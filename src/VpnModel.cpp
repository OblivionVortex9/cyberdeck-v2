#include "VpnModel.h"
#include <QLocale>
#include <QSet>
#include <algorithm>

VpnModel::VpnModel(QObject *parent) : QAbstractListModel(parent) {}
int VpnModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_rows.size(); }
QVariant VpnModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.column() != 0 || index.row() < 0 || index.row() >= count()) return {};
    const auto &r = m_rows[index.row()];
    switch (role) {
    case ItemKeyRole: return r.itemKey; case DisplayNameRole: return r.displayName; case AddressesRole: return r.addresses;
    case ProviderRole: return r.provider; case EntryKindRole: return r.entryKind; case StatusTextRole: return r.statusText;
    case StatusToneRole: return r.statusTone; case DetailRole: return r.detail; default: return {};
    }
}
QHash<int, QByteArray> VpnModel::roleNames() const
{
    return {{ItemKeyRole,"itemKey"},{DisplayNameRole,"displayName"},{AddressesRole,"addresses"},
            {ProviderRole,"provider"},{EntryKindRole,"entryKind"},{StatusTextRole,"statusText"},
            {StatusToneRole,"statusTone"},{DetailRole,"detail"}};
}
QString VpnModel::summary() const { return m_stale ? QStringLiteral("VPN readings are stale") : m_summary.isEmpty() ? QStringLiteral("VPN discovery inactive") : m_summary; }
QString VpnModel::lastUpdatedText() const
{
    return m_observed.isValid() ? QStringLiteral("Last VPN check: %1").arg(QLocale().toString(m_observed.toLocalTime().time(), QStringLiteral("HH:mm:ss")))
                               : QStringLiteral("Waiting for first VPN check");
}
void VpnModel::reconcile(const QVector<VpnReading> &rows)
{
    const int before = count();
    QSet<QString> ids; for (const auto &r : rows) ids.insert(r.itemKey);
    for (int i = count() - 1; i >= 0; --i) if (!ids.contains(m_rows[i].itemKey)) {
        beginRemoveRows({}, i, i); m_rows.removeAt(i); endRemoveRows();
    }
    for (int pos = 0; pos < rows.size(); ++pos) {
        int current = -1;
        for (int i = pos; i < count(); ++i) if (m_rows[i].itemKey == rows[pos].itemKey) { current = i; break; }
        if (current < 0) { beginInsertRows({}, pos, pos); m_rows.insert(pos, rows[pos]); endInsertRows(); }
        else {
            if (current != pos) { beginMoveRows({}, current, current, {}, pos); m_rows.move(current, pos); endMoveRows(); }
            m_rows[pos] = rows[pos]; emit dataChanged(index(pos), index(pos));
        }
    }
    if (before != count()) emit countChanged();
}
void VpnModel::applySnapshot(const VpnSnapshot &snapshot)
{
    if (snapshot.sequence <= m_sequence || !snapshot.observedAtUtc.isValid() || snapshot.readings.size() > 256) return;
    const auto age = snapshot.observedAtUtc.msecsTo(QDateTime::currentDateTimeUtc());
    if (age > staleAfterMs || age < -1000) return;
    QSet<QString> ids;
    for (const auto &r : snapshot.readings) {
        if (r.itemKey.isEmpty() || ids.contains(r.itemKey) || r.displayName.isEmpty() || r.provider.isEmpty()
            || r.statusText.isEmpty() || r.statusTone.isEmpty()
            || (r.entryKind != "self" && r.entryKind != "peer" && r.entryKind != "connection")) return;
        ids.insert(r.itemKey);
    }
    auto rows = snapshot.readings;
    std::stable_sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) {
        if ((a.entryKind == "self") != (b.entryKind == "self")) return a.entryKind == "self";
        if (a.connected != b.connected) return a.connected;
        const int provider = QString::compare(a.provider, b.provider, Qt::CaseInsensitive);
        if (provider) return provider < 0;
        const int name = QString::compare(a.displayName, b.displayName, Qt::CaseInsensitive);
        return name ? name < 0 : a.itemKey < b.itemKey;
    });
    m_sequence = snapshot.sequence; m_observed = snapshot.observedAtUtc.toUTC(); m_stale = false;
    m_summary = snapshot.summary; m_detail = snapshot.detail;
    reconcile(rows); emit stateChanged();
}
void VpnModel::invalidate(const QString &reason)
{
    for (auto &r : m_rows) { r.connected = false; r.statusText = QStringLiteral("Unavailable"); r.statusTone = QStringLiteral("#9bb5c8"); r.detail = reason; }
    if (count()) emit dataChanged(index(0), index(count() - 1));
    m_detail = reason;
}
void VpnModel::checkStale(const QDateTime &now)
{
    if (m_stale || !m_observed.isValid() || !now.isValid()) return;
    const auto age = m_observed.msecsTo(now);
    if (age <= staleAfterMs && age >= -1000) return;
    m_stale = true; invalidate(QStringLiteral("No fresh VPN observation")); emit stateChanged();
}
void VpnModel::reset() { m_sequence = 0; m_observed = {}; m_stale = false; m_summary.clear(); m_detail.clear(); reconcile({}); emit stateChanged(); }
void VpnModel::markStopped() { m_stale = false; m_summary = QStringLiteral("VPN discovery stopped"); invalidate(m_summary); emit stateChanged(); }
