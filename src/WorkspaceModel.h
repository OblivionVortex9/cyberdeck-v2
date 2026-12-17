#pragma once

#include "WorkspaceSnapshot.h"

#include <QObject>

class WorkspaceModel final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString summary READ summary NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString lastUpdatedText READ lastUpdatedText NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool hasSnapshot READ hasSnapshot NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool userAvailable READ userAvailable NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString displayName READ displayName NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString username READ username NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString userDetail READ userDetail NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool deviceAvailable READ deviceAvailable NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString deviceDetail READ deviceDetail NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool uptimeAvailable READ uptimeAvailable NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString uptimeText READ uptimeText NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString uptimeDetail READ uptimeDetail NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString localTimeText READ localTimeText NOTIFY clockChanged FINAL)
    Q_PROPERTY(QString localDateText READ localDateText NOTIFY clockChanged FINAL)
    Q_PROPERTY(QString timeZoneText READ timeZoneText NOTIFY clockChanged FINAL)
public:
    static constexpr qint64 staleAfterMs = 15000;
    explicit WorkspaceModel(QObject *parent = nullptr);
    QString summary() const;
    QString lastUpdatedText() const;
    bool hasSnapshot() const;
    bool stale() const;
    bool userAvailable() const;
    QString displayName() const;
    QString username() const;
    QString userDetail() const;
    bool deviceAvailable() const;
    QString deviceName() const;
    QString deviceDetail() const;
    bool uptimeAvailable() const;
    QString uptimeText() const;
    QString uptimeDetail() const;
    QString localTimeText() const;
    QString localDateText() const;
    QString timeZoneText() const;
public slots:
    void applySnapshot(const WorkspaceSnapshot &snapshot);
    void checkStale(const QDateTime &nowUtc);
    void updateClock(const QDateTime &now);
    void reset();
    void markStopped();
signals:
    void stateChanged();
    void clockChanged();
private:
    void invalidate(const QString &reason);
    WorkspaceSnapshot m_snapshot;
    QDateTime m_lastCheck;
    QDateTime m_clock;
    quint64 m_sequence = 0;
    bool m_stale = false;
    bool m_stopped = false;
};
