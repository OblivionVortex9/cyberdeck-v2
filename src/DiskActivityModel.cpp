#include "DiskActivityModel.h"
#include "LinuxDiskActivityProvider.h"

#include <QLocale>
#include <QSet>
#include <algorithm>
#include <cmath>

DiskActivityModel::DiskActivityModel(QObject *parent) : QAbstractListModel(parent) {}
int DiskActivityModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_rows.size(); }
int DiskActivityModel::count() const { return m_rows.size(); }
bool DiskActivityModel::stale() const { return m_stale; }
bool DiskActivityModel::hasSnapshot() const { return m_lastCheck.isValid(); }

QVariant DiskActivityModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.column() != 0
        || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto &r = m_rows[index.row()];
    switch (role) {
    case ItemKeyRole: return r.key;
    case DisplayNameRole: return r.label;
    case PercentageRole: return r.available ? QVariant(r.percentage) : QVariant();
    case AvailableRole: return r.available;
    case DetailRole: return r.detail;
    case ObservedAtRole: return r.available ? QVariant(r.observedAt) : QVariant();
    default: return {};
    }
}
QHash<int, QByteArray> DiskActivityModel::roleNames() const
{
    return {{ItemKeyRole,"itemKey"},{DisplayNameRole,"displayName"},{PercentageRole,"percentage"},
            {AvailableRole,"available"},{DetailRole,"detail"},{ObservedAtRole,"observedAt"}};
}
bool DiskActivityModel::aggregateAvailable() const
{
    return hasSnapshot() && !m_stale && !m_stopped && m_error.isEmpty() && !m_truncated && !m_rows.isEmpty()
        && std::all_of(m_rows.cbegin(), m_rows.cend(), [](const Row &r) { return r.available; });
}
QVariant DiskActivityModel::aggregatePercentage() const
{
    if (!aggregateAvailable()) return {};
    double maximum = 0;
    for (const auto &r : m_rows) maximum = std::max(maximum, r.percentage);
    return maximum;
}
QString DiskActivityModel::summary() const
{
    if (m_stopped) return tr("Disk activity monitoring stopped");
    if (m_stale) return tr("Disk activity readings are stale");
    if (!hasSnapshot()) return tr("Waiting for disk activity samples");
    if (!m_error.isEmpty()) return m_error;
    if (m_truncated) return tr("Disk inventory exceeds the supported limit; summary unavailable");
    if (m_rows.isEmpty()) return tr("Linux exposes no eligible whole-disk activity counters");
    return aggregateAvailable() ? tr("Live whole-disk I/O busy time") : tr("Some disk activity readings unavailable");
}
QString DiskActivityModel::lastUpdatedText() const
{
    return hasSnapshot() ? tr("Disk activity check: %1").arg(QLocale().toString(m_lastCheck.toLocalTime().time(), QStringLiteral("HH:mm:ss")))
                         : tr("Waiting for first disk activity check");
}
QString DiskActivityModel::aggregateDetail() const
{
    if (!aggregateAvailable()) {
        return summary() + tr(". DSK needs a valid sampling interval for every detected disk; unavailable data is not zero activity.");
    }
    const auto busiest = std::max_element(m_rows.cbegin(), m_rows.cend(), [](const Row &a, const Row &b) { return a.percentage < b.percentage; });
    return tr("DSK shows the busiest detected whole disk: %1. Sampling interval: %2 ms. I/O busy time is activity, not storage space or maximum throughput; parallel devices can process multiple requests at once.")
        .arg(busiest->label).arg(m_sampleWindowMs);
}
void DiskActivityModel::invalidate(const QString &detail)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        auto &r = m_rows[i];
        r.available = false; r.percentage = 0; r.detail = detail; r.observedAt = {};
        emit dataChanged(index(i), index(i), {AvailableRole,PercentageRole,DetailRole,ObservedAtRole});
    }
}
void DiskActivityModel::applySnapshot(const DiskActivitySnapshot &snapshot)
{
    if (!snapshot.collectedAtUtc.isValid() || snapshot.sequence <= m_lastSequence) return;
    const qint64 age = snapshot.collectedAtUtc.msecsTo(QDateTime::currentDateTimeUtc());
    if (age > staleAfterMs || age < -1000) return;
    m_lastSequence = snapshot.sequence; m_lastCheck = snapshot.collectedAtUtc.toUTC();
    m_sampleWindowMs = snapshot.sampleWindowMs; m_error = snapshot.error;
    m_stale = false; m_stopped = false; m_truncated = snapshot.truncated;
    if (!m_error.isEmpty()) { invalidate(m_error); emit stateChanged(); return; }
    auto readings = snapshot.readings;
    QSet<QString> wanted;
    bool validInventory = readings.size() <= LinuxDiskActivityProvider::maximumReadings;
    for (const auto &r : readings) {
        if (r.itemKey.isEmpty() || r.displayName.isEmpty() || wanted.contains(r.itemKey)) validInventory = false;
        wanted.insert(r.itemKey);
    }
    if (!validInventory) {
        m_error = tr("Disk activity inventory has invalid or duplicate identities");
        invalidate(m_error); emit stateChanged(); return;
    }
    std::sort(readings.begin(), readings.end(), [](const auto &a, const auto &b) { return a.itemKey < b.itemKey; });
    for (int i = m_rows.size() - 1; i >= 0; --i) {
        if (!wanted.contains(m_rows[i].key)) { beginRemoveRows({},i,i); m_rows.removeAt(i); endRemoveRows(); }
    }
    for (int i = 0; i < readings.size(); ++i) {
        const auto &reading = readings[i];
        if (i >= m_rows.size() || m_rows[i].key != reading.itemKey) {
            const auto found = std::find_if(m_rows.begin() + std::min(i, int(m_rows.size())), m_rows.end(),
                [&](const auto &r) { return r.key == reading.itemKey; });
            if (found == m_rows.end()) {
                beginInsertRows({},i,i); m_rows.insert(i, {reading.itemKey,reading.displayName,false,0,{}, {}}); endInsertRows();
            } else {
                const int from = int(found - m_rows.begin());
                beginMoveRows({},from,from,{},i); m_rows.move(from,i); endMoveRows();
            }
        }
        auto &r = m_rows[i];
        const bool available = reading.available && std::isfinite(reading.percentage) && reading.percentage >= 0
            && reading.percentage <= 100 && m_sampleWindowMs > 0
            && m_sampleWindowMs <= LinuxDiskActivityProvider::maximumSampleGapMs;
        const double percentage = available ? reading.percentage : 0;
        const QDateTime observed = available ? m_lastCheck : QDateTime();
        const QString detail = !reading.detail.isEmpty() ? reading.detail
            : available ? tr("Kernel whole-disk I/O busy time") : tr("Disk activity reading unavailable");
        if (r.label != reading.displayName || r.available != available || r.percentage != percentage
            || r.detail != detail || r.observedAt != observed) {
            r.label = reading.displayName; r.available = available; r.percentage = percentage;
            r.detail = detail; r.observedAt = observed;
            emit dataChanged(index(i),index(i),{DisplayNameRole,AvailableRole,PercentageRole,DetailRole,ObservedAtRole});
        }
    }
    emit stateChanged();
}
void DiskActivityModel::checkStale(const QDateTime &nowUtc)
{
    if (m_stale || m_stopped || !hasSnapshot() || !nowUtc.isValid()) return;
    const qint64 age = m_lastCheck.msecsTo(nowUtc);
    if (age <= staleAfterMs && age >= -1000) return;
    m_stale = true; invalidate(tr("No fresh disk activity sample; waiting for the provider")); emit stateChanged();
}
void DiskActivityModel::reset()
{
    m_lastSequence = 0; m_lastCheck = {}; m_sampleWindowMs = 0; m_error.clear();
    m_stale = m_stopped = m_truncated = false;
    invalidate(tr("Waiting for disk activity baseline")); emit stateChanged();
}
void DiskActivityModel::markStopped()
{
    m_stopped = true; m_stale = false;
    invalidate(tr("Disk activity monitoring stopped")); emit stateChanged();
}
