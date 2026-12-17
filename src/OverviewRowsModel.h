#pragma once

#include <QAbstractListModel>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QVector>

// A small, live selection of source rows. The complete source remains available
// to the details view; no provider work or eager delegate creation happens here.
class OverviewRowsModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY changed FINAL)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY changed FINAL)
public:
    enum Policy { FirstRows, Gpu, Sensors };
    Q_ENUM(Policy)
    explicit OverviewRowsModel(QAbstractItemModel *sourceModel, int limit,
                               Policy policy = FirstRows, QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return m_rows.size(); }
    int totalCount() const { return m_totalCount; }
signals:
    void changed();
private:
    struct Row { QString key; QPersistentModelIndex source; };
    QVector<Row> selectedRows() const;
    void synchronize();
    void sourceDataChanged(const QModelIndex &first, const QModelIndex &last,
                           const QList<int> &roles);
    QPointer<QAbstractItemModel> m_source;
    QHash<int, QByteArray> m_roles;
    QVector<Row> m_rows;
    int m_limit;
    Policy m_policy;
    int m_totalCount = 0;
    bool m_selectionPending = false;
};
