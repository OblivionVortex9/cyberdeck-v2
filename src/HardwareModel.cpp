#include "HardwareModel.h"

#include <QLocale>

#include <cmath>

namespace {
bool validPercentage(const HardwareReading &reading)
{
    return reading.available && std::isfinite(reading.percentage)
        && reading.percentage >= 0 && reading.percentage <= 100;
}
}

HardwareModel::HardwareModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_rows{{{QStringLiteral("cpu"), tr("CPU"), false, 0, tr("Waiting for first hardware check"), {}},
              {QStringLiteral("memory"), tr("Memory"), false, 0, tr("Waiting for first hardware check"), {}}}}
{
}

int HardwareModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant HardwareModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.column() != 0 || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    const auto &row = m_rows[static_cast<std::size_t>(index.row())];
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

QHash<int, QByteArray> HardwareModel::roleNames() const
{
    return {{ItemKeyRole, "itemKey"}, {DisplayNameRole, "displayName"},
            {PercentageRole, "percentage"}, {AvailableRole, "available"},
            {DetailRole, "detail"}, {ObservedAtRole, "observedAt"}};
}

QString HardwareModel::summary() const
{
    if (m_stopped) return tr("Hardware monitoring stopped");
    if (m_stale) return tr("Hardware readings are stale");
    if (!m_lastCheck.isValid()) return tr("Waiting for Linux hardware data");
    return m_rows[0].available && m_rows[1].available
        ? tr("Live readings from /proc") : tr("Some readings unavailable");
}

QString HardwareModel::lastUpdatedText() const
{
    return m_lastCheck.isValid()
        ? tr("Last check: %1").arg(QLocale().toString(m_lastCheck.toLocalTime().time(), QStringLiteral("HH:mm:ss")))
        : tr("Waiting for first hardware check");
}

bool HardwareModel::stale() const { return m_stale; }

void HardwareModel::updateRow(int rowIndex, bool available, double percentage,
                              const QString &detail, const QDateTime &observedAt)
{
    auto &row = m_rows[static_cast<std::size_t>(rowIndex)];
    const double normalized = available ? percentage : 0;
    const QDateTime timestamp = available ? observedAt : QDateTime();
    if (row.available == available && row.percentage == normalized
        && row.detail == detail && row.observedAt == timestamp) return;
    row.available = available;
    row.percentage = normalized;
    row.detail = detail;
    row.observedAt = timestamp;
    emit dataChanged(index(rowIndex), index(rowIndex),
                     {PercentageRole, AvailableRole, DetailRole, ObservedAtRole});
}

void HardwareModel::applySnapshot(const SystemSnapshot &snapshot)
{
    if (snapshot.sequence <= m_lastSequence || !snapshot.collectedAtUtc.isValid()) return;
    const qint64 age = snapshot.collectedAtUtc.msecsTo(QDateTime::currentDateTimeUtc());
    if (age > staleAfterMs || age < -1000) return;
    m_lastSequence = snapshot.sequence;
    m_lastCheck = snapshot.collectedAtUtc.toUTC();
    m_stale = false;
    m_stopped = false;
    const bool cpuAvailable = validPercentage(snapshot.cpu);
    updateRow(0, cpuAvailable, snapshot.cpu.percentage,
              cpuAvailable ? tr("Average across all logical CPUs")
                           : (snapshot.cpu.error.isEmpty() ? tr("CPU reading unavailable") : snapshot.cpu.error), m_lastCheck);
    const bool memoryAvailable = validPercentage(snapshot.memory)
        && snapshot.memoryTotalBytes > 0 && snapshot.memoryAvailableBytes <= snapshot.memoryTotalBytes;
    QString memoryDetail = snapshot.memory.error.isEmpty()
        ? tr("Memory reading unavailable") : snapshot.memory.error;
    if (memoryAvailable) {
        constexpr double bytesPerGiB = 1024.0 * 1024 * 1024;
        const auto used = snapshot.memoryTotalBytes - snapshot.memoryAvailableBytes;
        const QLocale locale;
        memoryDetail = tr("%1 GiB in use of %2 GiB; based on MemAvailable")
            .arg(locale.toString(used / bytesPerGiB, 'f', 2),
                 locale.toString(snapshot.memoryTotalBytes / bytesPerGiB, 'f', 2));
    }
    updateRow(1, memoryAvailable, snapshot.memory.percentage, memoryDetail, m_lastCheck);
    emit stateChanged();
}

void HardwareModel::checkStale(const QDateTime &nowUtc)
{
    if (m_stopped || m_stale || !m_lastCheck.isValid() || !nowUtc.isValid()) return;
    const qint64 age = m_lastCheck.msecsTo(nowUtc);
    if (age <= staleAfterMs && age >= -1000) return;
    m_stale = true;
    for (int row = 0; row < rowCount(); ++row) {
        updateRow(row, false, 0, tr("No fresh hardware reading; waiting for the provider"));
    }
    emit stateChanged();
}

void HardwareModel::reset()
{
    m_lastSequence = 0;
    m_lastCheck = {};
    m_stale = false;
    m_stopped = false;
    for (int row = 0; row < rowCount(); ++row) {
        updateRow(row, false, 0, tr("Waiting for first hardware check"));
    }
    emit stateChanged();
}

void HardwareModel::markStopped()
{
    m_stopped = true;
    m_stale = false;
    for (int row = 0; row < rowCount(); ++row) {
        updateRow(row, false, 0, tr("Hardware monitoring stopped"));
    }
    emit stateChanged();
}
