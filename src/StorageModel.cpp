#include "StorageModel.h"

#include <QLocale>

#include <cmath>

namespace {
bool usable(const StorageReading &reading)
{
    if (!reading.available || reading.mountPoint.isEmpty()
        || reading.totalBytes <= 0 || reading.freeBytes < 0 || reading.availableBytes < 0
        || reading.availableBytes > reading.freeBytes || reading.freeBytes > reading.totalBytes
        || !std::isfinite(reading.percentage) || reading.percentage < 0 || reading.percentage > 100) return false;
    const double calculated = static_cast<double>(100.0L
        * static_cast<long double>(reading.totalBytes - reading.freeBytes) / reading.totalBytes);
    return std::abs(calculated - reading.percentage) <= 0.000001;
}

bool sameMountedVolume(const StorageReading &system, const StorageReading &home)
{
    return usable(system) && usable(home) && !system.device.isEmpty() && !system.fileSystemType.isEmpty()
        && system.mountPoint == home.mountPoint && system.readOnly == home.readOnly
        && system.device == home.device && system.fileSystemType == home.fileSystemType
        && system.subvolume == home.subvolume;
}
}

StorageModel::StorageModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_rows{{QStringLiteral("system"), tr("System storage"), false, 0, tr("Waiting for first storage check"), {}},
             {QStringLiteral("home"), tr("Home storage"), false, 0, tr("Waiting for first storage check"), {}}}
{
}

int StorageModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

QVariant StorageModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.column() != 0
        || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto &row = m_rows[index.row()];
    switch (role) {
    case ItemKeyRole: return row.key;
    case DisplayNameRole: return row.label;
    case PercentageRole: return row.available ? QVariant(row.percentage) : QVariant();
    case AvailableRole: return row.available;
    case DetailRole: return row.detail;
    case ObservedAtRole: return row.available ? QVariant(row.observedAt) : QVariant();
    default: return {};
    }
}

QHash<int, QByteArray> StorageModel::roleNames() const
{
    return {{ItemKeyRole, "itemKey"}, {DisplayNameRole, "displayName"}, {PercentageRole, "percentage"},
            {AvailableRole, "available"}, {DetailRole, "detail"}, {ObservedAtRole, "observedAt"}};
}

QString StorageModel::summary() const
{
    if (m_stopped) return tr("Storage monitoring stopped");
    if (m_stale) return tr("Storage readings are stale");
    if (!hasSnapshot()) return tr("Waiting for storage data");
    for (const auto &row : m_rows) {
        if (!row.available) return tr("Some storage readings unavailable");
    }
    return tr("Live filesystem usage");
}

QString StorageModel::lastUpdatedText() const
{
    return hasSnapshot()
        ? tr("Storage check: %1").arg(QLocale().toString(m_lastCheck.toLocalTime().time(), QStringLiteral("HH:mm:ss")))
        : tr("Waiting for first storage check");
}

bool StorageModel::stale() const { return m_stale; }
bool StorageModel::hasSnapshot() const { return m_lastCheck.isValid(); }

void StorageModel::setShared(bool shared)
{
    if (shared && m_rows.size() == 2) {
        beginRemoveRows({}, 1, 1);
        m_rows.removeAt(1);
        endRemoveRows();
    } else if (!shared && m_rows.size() == 1) {
        beginInsertRows({}, 1, 1);
        m_rows.append({QStringLiteral("home"), tr("Home storage"), false, 0,
                       tr("Waiting for first storage check"), {}});
        endInsertRows();
    }
    const QString label = shared ? tr("System & home storage") : tr("System storage");
    if (m_rows[0].label != label) {
        m_rows[0].label = label;
        emit dataChanged(index(0), index(0), {DisplayNameRole});
    }
}

void StorageModel::updateRow(int rowIndex, const StorageReading &reading)
{
    auto &row = m_rows[rowIndex];
    const bool available = usable(reading);
    const double percentage = available ? reading.percentage : 0;
    const QDateTime timestamp = available ? m_lastCheck : QDateTime();
    QString detail = reading.error.isEmpty() ? tr("Storage reading unavailable") : reading.error;
    if (available) {
        constexpr double bytesPerGiB = 1024.0 * 1024 * 1024;
        const QLocale locale;
        detail = tr("%1 GiB used of %2 GiB; %3 GiB available to you")
            .arg(locale.toString((reading.totalBytes - reading.freeBytes) / bytesPerGiB, 'f', 2),
                 locale.toString(reading.totalBytes / bytesPerGiB, 'f', 2),
                 locale.toString(reading.availableBytes / bytesPerGiB, 'f', 2));
        if (reading.readOnly) detail += tr(" · Read-only filesystem");
    }
    if (row.available == available && row.percentage == percentage
        && row.observedAt == timestamp && row.detail == detail) return;
    row.available = available;
    row.percentage = percentage;
    row.observedAt = timestamp;
    row.detail = detail;
    emit dataChanged(index(rowIndex), index(rowIndex),
                     {PercentageRole, AvailableRole, DetailRole, ObservedAtRole});
}

void StorageModel::applySnapshot(const StorageSnapshot &snapshot)
{
    if (snapshot.sequence <= m_lastSequence || !snapshot.collectedAtUtc.isValid()) return;
    const qint64 age = snapshot.collectedAtUtc.msecsTo(QDateTime::currentDateTimeUtc());
    if (age > staleAfterMs || age < -1000) return;
    m_lastSequence = snapshot.sequence;
    m_lastCheck = snapshot.collectedAtUtc.toUTC();
    m_stale = false;
    m_stopped = false;
    const bool shared = sameMountedVolume(snapshot.system, snapshot.home);
    setShared(shared);
    updateRow(0, snapshot.system);
    if (!shared) updateRow(1, snapshot.home);
    emit stateChanged();
}

void StorageModel::invalidate(const QString &reason)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        StorageReading unavailable;
        unavailable.error = reason;
        updateRow(i, unavailable);
    }
}

void StorageModel::checkStale(const QDateTime &nowUtc)
{
    if (m_stale || m_stopped || !hasSnapshot() || !nowUtc.isValid()) return;
    const qint64 age = m_lastCheck.msecsTo(nowUtc);
    if (age <= staleAfterMs && age >= -1000) return;
    m_stale = true;
    invalidate(tr("No fresh storage reading; waiting for the provider"));
    emit stateChanged();
}

void StorageModel::reset()
{
    m_lastCheck = {};
    m_lastSequence = 0;
    m_stale = false;
    m_stopped = false;
    setShared(false);
    invalidate(tr("Waiting for first storage check"));
    emit stateChanged();
}

void StorageModel::markStopped()
{
    m_stopped = true;
    m_stale = false;
    invalidate(tr("Storage monitoring stopped"));
    emit stateChanged();
}
