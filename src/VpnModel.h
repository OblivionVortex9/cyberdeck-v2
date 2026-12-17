#pragma once
#include "VpnSnapshot.h"
#include <QAbstractListModel>

class VpnModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY stateChanged)
    Q_PROPERTY(QString detail READ detail NOTIFY stateChanged)
    Q_PROPERTY(QString lastUpdatedText READ lastUpdatedText NOTIFY stateChanged)
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged)
public:
    enum Role { ItemKeyRole = Qt::UserRole + 1, DisplayNameRole, AddressesRole, ProviderRole,
                EntryKindRole, StatusTextRole, StatusToneRole, DetailRole };
    static constexpr qint64 staleAfterMs = 30000;
    explicit VpnModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    int count() const { return m_rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString summary() const;
    QString detail() const { return m_detail; }
    QString lastUpdatedText() const;
    bool stale() const { return m_stale; }
public slots:
    void applySnapshot(const VpnSnapshot &snapshot);
    void checkStale(const QDateTime &now);
    void reset();
    void markStopped();
signals:
    void countChanged();
    void stateChanged();
private:
    void reconcile(const QVector<VpnReading> &rows);
    void invalidate(const QString &reason);
    QVector<VpnReading> m_rows;
    quint64 m_sequence = 0;
    QDateTime m_observed;
    QString m_summary, m_detail;
    bool m_stale = false;
};
