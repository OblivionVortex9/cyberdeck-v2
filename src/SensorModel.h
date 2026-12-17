#pragma once

#include "SensorSnapshot.h"

#include <QAbstractListModel>

struct SensorPresentation
{
    bool available = false;
    QString displayName;
    QString valueText;
    QString detail;
    QString statusText;
    QString statusTone;
    QString kind;
    QString previewName;
    QString summaryGroup;
    int summaryPriority = 0;
};

class SensorModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString summary READ summary NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString lastUpdatedText READ lastUpdatedText NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool hasSnapshot READ hasSnapshot NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged FINAL)
public:
    enum Role { ItemKeyRole = Qt::UserRole + 1, DisplayNameRole, ValueTextRole,
                AvailableRole, DetailRole, StatusTextRole, StatusToneRole,
                KindRole, PreviewNameRole, SummaryGroupRole, SummaryPriorityRole };
    Q_ENUM(Role)
    static constexpr qint64 staleAfterMs = 10000;
    explicit SensorModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QString summary() const;
    QString lastUpdatedText() const;
    bool hasSnapshot() const;
    bool stale() const;
    static SensorPresentation present(const RawSensorReading &reading);
public slots:
    void applySnapshot(const SensorSnapshot &snapshot);
    void checkStale(const QDateTime &nowUtc);
    void reset();
    void markStopped();
signals:
    void stateChanged();
private:
    struct Row { QString key; SensorPresentation presentation; };
    void invalidate(const QString &reason);
    QVector<Row> m_rows;
    quint64 m_lastSequence = 0;
    QDateTime m_lastCheck;
    QString m_error;
    bool m_truncated = false;
    bool m_stale = false;
    bool m_stopped = false;
};
