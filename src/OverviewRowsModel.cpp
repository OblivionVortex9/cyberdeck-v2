#include "OverviewRowsModel.h"

#include <QSet>
#include <algorithm>

namespace {
int groupOrder(const QString &group)
{
    if (group == QStringLiteral("processor")) return 0;
    if (group == QStringLiteral("graphics")) return 1;
    if (group == QStringLiteral("network")) return 2;
    if (group == QStringLiteral("firmware")) return 3;
    if (group == QStringLiteral("device")) return 4;
    if (group == QStringLiteral("storage")) return 5;
    return 6;
}
}

OverviewRowsModel::OverviewRowsModel(QAbstractItemModel *sourceModel, int limit,
                                   Policy policy, QObject *parent)
    : QAbstractListModel(parent), m_source(sourceModel),
      m_roles(sourceModel ? sourceModel->roleNames() : QHash<int, QByteArray>()),
      m_limit(qMax(0, limit)), m_policy(policy)
{
    if (m_source) {
        connect(m_source, &QAbstractItemModel::dataChanged, this, &OverviewRowsModel::sourceDataChanged);
        connect(m_source, &QAbstractItemModel::rowsInserted, this, &OverviewRowsModel::synchronize);
        connect(m_source, &QAbstractItemModel::rowsRemoved, this, &OverviewRowsModel::synchronize);
        connect(m_source, &QAbstractItemModel::rowsMoved, this, &OverviewRowsModel::synchronize);
        connect(m_source, &QAbstractItemModel::modelReset, this, &OverviewRowsModel::synchronize);
        connect(m_source, &QAbstractItemModel::layoutChanged, this, &OverviewRowsModel::synchronize);
        connect(m_source, &QObject::destroyed, this, [this] { m_source = nullptr; synchronize(); });
    }
    synchronize();
}

int OverviewRowsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

QVariant OverviewRowsModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.column() != 0
        || index.row() < 0 || index.row() >= m_rows.size() || !m_source) return {};
    return m_source->data(m_rows[index.row()].source, role);
}

QHash<int, QByteArray> OverviewRowsModel::roleNames() const { return m_roles; }

void OverviewRowsModel::sourceDataChanged(const QModelIndex &first, const QModelIndex &last,
                                        const QList<int> &roles)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        const auto &source = m_rows[i].source;
        if (source.isValid() && source.parent() == first.parent()
            && source.row() >= first.row() && source.row() <= last.row()) emit dataChanged(index(i), index(i), roles);
    }
    bool selectionChanged = roles.isEmpty();
    for (const auto &name : {QByteArrayLiteral("itemKey"), QByteArrayLiteral("available"),
                             QByteArrayLiteral("kind"), QByteArrayLiteral("summaryGroup"), QByteArrayLiteral("summaryPriority")}) {
        selectionChanged |= roles.contains(m_roles.key(name, -1));
    }
    if (!selectionChanged || m_selectionPending) return;
    // Providers often update every source row in one snapshot. Select once at
    // the next event turn, rather than sorting the whole inventory per value.
    m_selectionPending = true;
    QMetaObject::invokeMethod(this, [this] { m_selectionPending = false; synchronize(); }, Qt::QueuedConnection);
}

QVector<OverviewRowsModel::Row> OverviewRowsModel::selectedRows() const
{
    QVector<Row> selected;
    if (!m_source || m_limit == 0) return selected;
    const int keyRole = m_roles.key(QByteArrayLiteral("itemKey"), -1);
    if (keyRole < 0) return selected;
    const int availableRole = m_roles.key(QByteArrayLiteral("available"), -1);
    const int kindRole = m_roles.key(QByteArrayLiteral("kind"), -1);
    const int groupRole = m_roles.key(QByteArrayLiteral("summaryGroup"), -1);
    const int priorityRole = m_roles.key(QByteArrayLiteral("summaryPriority"), -1);
    struct Candidate {
        Row row;
        bool available;
        QString kind, group;
        int priority;
    };
    QVector<Candidate> candidates;
    const int sourceCount = m_source->rowCount();
    candidates.reserve(sourceCount);
    QSet<QString> keys;
    for (int i = 0; i < sourceCount; ++i) {
        const auto sourceIndex = m_source->index(i, 0);
        const auto key = m_source->data(sourceIndex, keyRole).toString();
        if (key.isEmpty() || keys.contains(key)) continue;
        keys.insert(key);
        if (m_policy == FirstRows) {
            selected.append({key, sourceIndex});
            if (selected.size() >= m_limit) break;
            continue;
        }
        candidates.append({{key, sourceIndex}, m_source->data(sourceIndex, availableRole).toBool(),
                           m_source->data(sourceIndex, kindRole).toString(),
                           m_source->data(sourceIndex, groupRole).toString(),
                           m_source->data(sourceIndex, priorityRole).toInt()});
    }
    if (m_policy == FirstRows) return selected;
    if (m_policy == Gpu) {
        std::stable_sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) { return a.available > b.available; });
        for (const auto &candidate : candidates) {
            selected.append(candidate.row);
            if (selected.size() >= qMin(m_limit, 2)) break;
        }
        return selected;
    }
    std::sort(candidates.begin(), candidates.end(), [](const auto &a, const auto &b) {
        if (a.available != b.available) return a.available > b.available;
        if (groupOrder(a.group) != groupOrder(b.group)) return groupOrder(a.group) < groupOrder(b.group);
        if (a.priority != b.priority) return a.priority < b.priority;
        return a.row.key < b.row.key;
    });
    QVector<Candidate> temperatures, fans;
    QSet<QString> chosen;
    QSet<QString> groups;
    auto takeTemperature = [&](const Candidate &candidate) {
        if (temperatures.size() >= 3 || chosen.contains(candidate.row.key)) return;
        temperatures.append(candidate); chosen.insert(candidate.row.key); groups.insert(candidate.group);
    };
    // Diverse available components first, then remaining valid temperatures.
    // Unavailable rows only fill a shortage; they never displace a live reading.
    for (const bool available : {true, false}) {
        for (const auto &candidate : candidates) {
            if (candidate.kind == QStringLiteral("temperature") && candidate.available == available && !groups.contains(candidate.group)) takeTemperature(candidate);
        }
        for (const auto &candidate : candidates) {
            if (candidate.kind == QStringLiteral("temperature") && candidate.available == available) takeTemperature(candidate);
        }
    }
    for (const auto &candidate : candidates) {
        if (candidate.kind == QStringLiteral("fan") && fans.size() < 2) fans.append(candidate);
    }
    // Keep the displayed component order stable when all values become stale.
    std::sort(temperatures.begin(), temperatures.end(), [](const auto &a, const auto &b) {
        if (groupOrder(a.group) != groupOrder(b.group)) return groupOrder(a.group) < groupOrder(b.group);
        if (a.priority != b.priority) return a.priority < b.priority;
        return a.row.key < b.row.key;
    });
    for (const auto &candidate : temperatures) if (selected.size() < m_limit) selected.append(candidate.row);
    for (const auto &candidate : fans) if (selected.size() < m_limit) selected.append(candidate.row);
    return selected;
}

void OverviewRowsModel::synchronize()
{
    const auto desired = selectedRows();
    const int oldCount = m_rows.size();
    const int oldTotal = m_totalCount;
    m_totalCount = m_source ? m_source->rowCount() : 0;
    QSet<QString> wanted;
    for (const auto &row : desired) wanted.insert(row.key);
    for (int i = m_rows.size() - 1; i >= 0; --i) {
        if (!wanted.contains(m_rows[i].key)) {
            beginRemoveRows({}, i, i); m_rows.removeAt(i); endRemoveRows();
        }
    }
    for (int i = 0; i < desired.size(); ++i) {
        int found = -1;
        for (int j = i; j < m_rows.size(); ++j) if (m_rows[j].key == desired[i].key) { found = j; break; }
        if (found < 0) {
            beginInsertRows({}, i, i); m_rows.insert(i, desired[i]); endInsertRows();
        } else {
            if (found != i) { beginMoveRows({}, found, found, {}, i); m_rows.move(found, i); endMoveRows(); }
            m_rows[i].source = desired[i].source;
            emit dataChanged(index(i), index(i));
        }
    }
    if (oldCount != m_rows.size() || oldTotal != m_totalCount) emit changed();
}
