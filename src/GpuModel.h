#pragma once
#include "GpuSnapshot.h"
#include <QAbstractListModel>

class GpuModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString summary READ summary NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString lastUpdatedText READ lastUpdatedText NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool hasSnapshot READ hasSnapshot NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged FINAL)
public:
    enum Role { ItemKeyRole = Qt::UserRole + 1, DisplayNameRole, PercentageRole, AvailableRole, DetailRole, ObservedAtRole };
    Q_ENUM(Role)
    static constexpr qint64 staleAfterMs = 10000;
    explicit GpuModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString summary() const;
    QString lastUpdatedText() const;
    bool hasSnapshot() const;
    bool stale() const;
public slots:
    void applySnapshot(const GpuSnapshot &snapshot);
    void checkStale(const QDateTime &now);
    void reset();
    void markStopped();
signals:
    void stateChanged();
private:
    struct Row { GpuReading reading; QDateTime observedAt; };
    void invalidate(const QString &detail);
    QVector<Row> m_rows;
    quint64 m_sequence = 0;
    QDateTime m_lastCheck;
    QString m_error;
    bool m_stale = false;
    bool m_stopped = false;
};
