#pragma once
#include <QObject>
#include <QLocalServer>
#include <QLockFile>
#include <QJsonObject>
#include <functional>
#include <memory>

class DesktopControl final : public QObject {
    Q_OBJECT
public:
    explicit DesktopControl(QObject *parent = nullptr);
    bool listen(std::function<QJsonObject()> status, QString &error);
    static QJsonObject request(const QByteArray &command, QString &error, bool *unavailable = nullptr);
    static QString socketPath();
private:
    QLocalServer m_server;
    std::unique_ptr<QLockFile> m_lock;
};
