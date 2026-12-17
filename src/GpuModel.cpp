#include "GpuModel.h"
#include "GpuProbe.h"
#include <QLocale>
#include <QSet>
#include <cmath>

GpuModel::GpuModel(QObject *parent) : QAbstractListModel(parent) {}
int GpuModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_rows.size(); }
QVariant GpuModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.column() != 0 || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto &row = m_rows[index.row()];
    switch (role) {
    case ItemKeyRole: return row.reading.itemKey;
    case DisplayNameRole: return row.reading.displayName;
    case AvailableRole: return row.reading.available;
    case PercentageRole: return row.reading.available ? QVariant(row.reading.percentage) : QVariant();
    case DetailRole: return row.reading.detail;
    case ObservedAtRole: return row.reading.available ? QVariant(row.observedAt) : QVariant();
    default: return {};
    }
}
QHash<int, QByteArray> GpuModel::roleNames() const
{
    return {{ItemKeyRole,"itemKey"},{DisplayNameRole,"displayName"},{PercentageRole,"percentage"},
            {AvailableRole,"available"},{DetailRole,"detail"},{ObservedAtRole,"observedAt"}};
}
QString GpuModel::summary() const
{
    if (m_stopped) return tr("GPU monitoring stopped");
    if (m_stale) return tr("GPU readings are stale");
    if (!hasSnapshot()) return tr("Waiting for GPU discovery");
    if (!m_error.isEmpty()) return m_error;
    if (m_rows.isEmpty()) return tr("No graphics adapters detected");
    for (const auto &row : m_rows) if (!row.reading.available) return tr("Some GPU usage readings are unavailable");
    return tr("Live GPU usage");
}
QString GpuModel::lastUpdatedText() const
{
    return hasSnapshot() ? tr("GPU check: %1").arg(QLocale().toString(m_lastCheck.toLocalTime().time(), QStringLiteral("HH:mm:ss"))) : tr("Waiting for first GPU check");
}
bool GpuModel::hasSnapshot() const { return m_lastCheck.isValid(); }
bool GpuModel::stale() const { return m_stale; }
void GpuModel::invalidate(const QString &detail)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        m_rows[i].reading.available = false;
        m_rows[i].reading.percentage = 0;
        m_rows[i].reading.detail = detail;
        m_rows[i].observedAt = {};
        emit dataChanged(index(i), index(i), {AvailableRole, PercentageRole, DetailRole, ObservedAtRole});
    }
}
void GpuModel::applySnapshot(const GpuSnapshot &snapshot)
{
    if (snapshot.sequence <= m_sequence || !snapshot.collectedAtUtc.isValid()) return;
    const auto age = snapshot.collectedAtUtc.msecsTo(QDateTime::currentDateTimeUtc());
    if (age > staleAfterMs || age < -1000) return;
    QSet<QString> keys;
    if (snapshot.readings.size() > GpuProbe::adapterLimit) return;
    for (const auto &row : snapshot.readings) {
        if (row.itemKey.isEmpty() || row.displayName.isEmpty() || row.itemKey.size() > 1024 || row.displayName.size() > 1024
            || row.detail.size() > 1024 || keys.contains(row.itemKey)) return;
        keys.insert(row.itemKey);
    }
    m_sequence = snapshot.sequence;
    m_lastCheck = snapshot.collectedAtUtc.toUTC();
    m_stale = m_stopped = false;
    m_error = snapshot.error;
    if (!m_error.isEmpty()) { invalidate(m_error); emit stateChanged(); return; }
    for (int i = m_rows.size() - 1; i >= 0; --i) {
        if (!keys.contains(m_rows[i].reading.itemKey)) { beginRemoveRows({},i,i); m_rows.removeAt(i); endRemoveRows(); }
    }
    for (auto reading : snapshot.readings) {
        int found = -1;
        for (int i = 0; i < m_rows.size(); ++i) if (m_rows[i].reading.itemKey == reading.itemKey) { found=i; break; }
        if (reading.available && (!std::isfinite(reading.percentage) || reading.percentage < 0 || reading.percentage > 100)) {
            reading.available=false; reading.detail=tr("GPU usage is outside the supported range");
        }
        if (!reading.available) reading.percentage=0;
        const QDateTime observed = reading.available ? m_lastCheck : QDateTime();
        if (found < 0) {
            const int at=m_rows.size(); beginInsertRows({},at,at); m_rows.append({reading,observed}); endInsertRows();
        } else {
            m_rows[found]={reading,observed};
            emit dataChanged(index(found),index(found),{DisplayNameRole,AvailableRole,PercentageRole,DetailRole,ObservedAtRole});
        }
    }
    emit stateChanged();
}
void GpuModel::checkStale(const QDateTime &now)
{
    if (!hasSnapshot() || m_stale || m_stopped || !now.isValid()) return;
    const auto age=m_lastCheck.msecsTo(now);
    if (age <= staleAfterMs && age >= -1000) return;
    m_stale=true; invalidate(tr("No fresh GPU reading; waiting for the provider")); emit stateChanged();
}
void GpuModel::reset()
{
    m_sequence=0; m_lastCheck={}; m_error.clear(); m_stale=m_stopped=false;
    invalidate(tr("Waiting for GPU discovery")); emit stateChanged();
}
void GpuModel::markStopped()
{
    m_stopped=true; m_stale=false; invalidate(tr("GPU monitoring stopped")); emit stateChanged();
}
