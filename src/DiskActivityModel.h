#pragma once

#include "DiskActivitySnapshot.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QVariant>
#include <QVector>

class DiskActivityModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString summary READ summary NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString lastUpdatedText READ lastUpdatedText NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool hasSnapshot READ hasSnapshot NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool aggregateAvailable READ aggregateAvailable NOTIFY stateChanged FINAL)
    Q_PROPERTY(QVariant aggregatePercentage READ aggregatePercentage NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString aggregateDetail READ aggregateDetail NOTIFY stateChanged FINAL)
public:
    enum Role { ItemKeyRole = Qt::UserRole + 1, DisplayNameRole, PercentageRole,
                AvailableRole, DetailRole, ObservedAtRole };
    Q_ENUM(Role)
    static constexpr qint64 staleAfterMs = 5000;
    explicit DiskActivityModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const;
    QString summary() const;
    QString lastUpdatedText() const;
    bool stale() const;
    bool hasSnapshot() const;
    bool aggregateAvailable() const;
    QVariant aggregatePercentage() const;
    QString aggregateDetail() const;
public slots:
    void applySnapshot(const DiskActivitySnapshot &snapshot);
    void checkStale(const QDateTime &nowUtc);
    void reset();
    void markStopped();
signals:
    void stateChanged();
private:
    struct Row {
        QString key, label;
        bool available = false;
        double percentage = 0;
        QString detail;
        QDateTime observedAt;
    };
    void invalidate(const QString &detail);
    QVector<Row> m_rows;
    quint64 m_lastSequence = 0;
    QDateTime m_lastCheck;
    qint64 m_sampleWindowMs = 0;
    QString m_error;
    bool m_stale = false, m_stopped = false, m_truncated = false;
};
