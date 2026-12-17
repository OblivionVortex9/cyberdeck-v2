#pragma once
#include "NetworkSnapshot.h"
#include "VpnModel.h"
#include <QAbstractListModel>

class NetworkRows final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { ItemKeyRole = Qt::UserRole + 1, DisplayNameRole, AddressesRole, DetailRole,
                StatusTextRole, StatusToneRole, TargetRole, LatencyTextRole, LatencyToneRole,
                LossTextRole, LossToneRole, DisconnectsTextRole, LastSuccessTextRole };
    explicit NetworkRows(bool health, QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void setInterfaces(const QVector<NetworkInterfaceReading> &interfaces);
    void setHealth(const QVector<NetworkHealthReading> &health);
    void invalidateInterfaces(const QString &reason);
private:
    bool m_health;
    QVector<NetworkInterfaceReading> m_interfaces;
    QVector<NetworkHealthReading> m_readings;
};

class NetworkModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *interfaces READ interfaces CONSTANT)
    Q_PROPERTY(QAbstractItemModel *health READ health CONSTANT)
    Q_PROPERTY(QObject *vpn READ vpn CONSTANT)
    Q_PROPERTY(QString primaryAddressText READ primaryAddressText NOTIFY stateChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY stateChanged)
    Q_PROPERTY(QString lastUpdatedText READ lastUpdatedText NOTIFY stateChanged)
    Q_PROPERTY(bool hasSnapshot READ hasSnapshot NOTIFY stateChanged)
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged)
public:
    static constexpr qint64 staleAfterMs = 15000;
    explicit NetworkModel(QObject *parent = nullptr);
    QAbstractItemModel *interfaces() { return &m_interfaces; }
    QAbstractItemModel *health() { return &m_health; }
    QObject *vpn() { return &m_vpn; }
    VpnModel *vpnModel() { return &m_vpn; }
    QString primaryAddressText() const { return m_primaryAddressText; }
    QString summary() const;
    QString lastUpdatedText() const;
    bool hasSnapshot() const { return m_lastCheck.isValid(); }
    bool stale() const { return m_stale; }
public slots:
    void applySnapshot(const NetworkSnapshot &snapshot);
    void checkStale(const QDateTime &now);
    void reset();
    void markStopped();
signals:
    void stateChanged();
private:
    void unavailable(const QString &reason);
    NetworkRows m_interfaces, m_health;
    VpnModel m_vpn;
    quint64 m_sequence = 0;
    QDateTime m_lastCheck;
    QString m_summary;
    QString m_primaryAddressText = QStringLiteral("Unavailable");
    bool m_stale = false;
};
