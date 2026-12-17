#pragma once

#include "StorageSnapshot.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QVector>

class StorageModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString summary READ summary NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString lastUpdatedText READ lastUpdatedText NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool hasSnapshot READ hasSnapshot NOTIFY stateChanged FINAL)

public:
    enum Role {
        ItemKeyRole = Qt::UserRole + 1,
        DisplayNameRole,
        PercentageRole,
        AvailableRole,
        DetailRole,
        ObservedAtRole
    };
    Q_ENUM(Role)
    static constexpr qint64 staleAfterMs = 15000;
    explicit StorageModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString summary() const;
    QString lastUpdatedText() const;
    bool stale() const;
    bool hasSnapshot() const;

public slots:
    void applySnapshot(const StorageSnapshot &snapshot);
    void checkStale(const QDateTime &nowUtc);
    void reset();
    void markStopped();

signals:
    void stateChanged();

private:
    struct Row {
        QString key;
        QString label;
        bool available = false;
        double percentage = 0;
        QString detail;
        QDateTime observedAt;
    };
    void setShared(bool shared);
    void updateRow(int row, const StorageReading &reading);
    void invalidate(const QString &reason);
    QVector<Row> m_rows;
    QDateTime m_lastCheck;
    quint64 m_lastSequence = 0;
    bool m_stale = false;
    bool m_stopped = false;
};
