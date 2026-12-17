#pragma once

#include <QObject>
#include <QProcess>
#include <QTimer>

#include <functional>

// Offscreen diagnostic for the installed application. Child I/O stays async;
// no normal providers, network checks or user-setting writes are started.
class InstallationCheck final : public QObject
{
    Q_OBJECT
public:
    explicit InstallationCheck(std::function<void(int)> completed, QObject *parent = nullptr);
    ~InstallationCheck() override;
    void start();

private:
    void next();
    void readOutput();
    void finish(int code, const QString &message);
    bool decodeCurrent(QString &error) const;

    std::function<void(int)> m_completed;
    QProcess m_process;
    QTimer m_deadline;
    QByteArray m_output;
    QString m_failure;
    int m_index = 0;
    bool m_done = false;
};
