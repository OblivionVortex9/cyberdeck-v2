#pragma once

#include "SystemSnapshot.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QString>

#include <array>

class HardwareModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString summary READ summary NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString lastUpdatedText READ lastUpdatedText NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged FINAL)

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
    static constexpr qint64 staleAfterMs = 5000;

    explicit HardwareModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString summary() const;
    QString lastUpdatedText() const;
    bool stale() const;

public slots:
    void applySnapshot(const SystemSnapshot &snapshot);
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
    void updateRow(int row, bool available, double percentage,
                   const QString &detail, const QDateTime &observedAt = {});
    std::array<Row, 2> m_rows;
    quint64 m_lastSequence = 0;
    QDateTime m_lastCheck;
    bool m_stale = false;
    bool m_stopped = false;
};
