#include "DesktopControl.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QCoreApplication>
#include <QTimer>
#include <unistd.h>
#include <sys/stat.h>

namespace {
QString runtimeRoot()
{
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (QDir::isAbsolutePath(runtime) && !runtime.isEmpty()) return QDir::cleanPath(runtime);
    const QString cache = qEnvironmentVariable("XDG_CACHE_HOME");
    return QDir(QDir::isAbsolutePath(cache) && !cache.isEmpty() ? cache : QDir::home().filePath(QStringLiteral(".cache")))
        .filePath(QStringLiteral("DesktopMonitor/runtime"));
}
bool secureRuntime(QString &error)
{
    const QString path = runtimeRoot();
    if (QFileInfo(path).isSymbolicLink()) { error = QStringLiteral("Runtime directory must not be a symbolic link."); return false; }
    const bool existed = QFileInfo::exists(path);
    if (!existed && !QDir().mkpath(path)) { error = QStringLiteral("Cannot create per-user runtime directory."); return false; }
    if (!existed) QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    const QFileInfo info(path);
    if (!info.isDir() || info.ownerId() != uint(geteuid())
        || (info.permissions() & (QFile::WriteGroup | QFile::WriteOther | QFile::ReadGroup | QFile::ReadOther | QFile::ExeGroup | QFile::ExeOther))) {
        error = QStringLiteral("Runtime directory must be private to the current Linux account."); return false;
    }
    return true;
}
}
DesktopControl::DesktopControl(QObject *parent) : QObject(parent) {}
QString DesktopControl::socketPath() { return QDir(runtimeRoot()).filePath(QStringLiteral("cyberdeck-v2.socket")); }

bool DesktopControl::listen(std::function<QJsonObject()> status, QString &error)
{
    if (!secureRuntime(error)) return false;
    const QString path = socketPath();
    if (QFileInfo(path).isSymbolicLink() || QFileInfo(path + QStringLiteral(".lock")).isSymbolicLink()) {
        error = QStringLiteral("Refusing a symbolic link in the desktop control path."); return false;
    }
    m_lock = std::make_unique<QLockFile>(path + QStringLiteral(".lock"));
    if (!m_lock->tryLock(0)) { error = QStringLiteral("Cyberdeck v2 is already running for this user."); return false; }
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    if (QFileInfo::exists(path)) {
        struct stat state{};
        if (lstat(path.toLocal8Bit().constData(), &state) != 0 || !S_ISSOCK(state.st_mode) || state.st_uid != geteuid()) {
            error = QStringLiteral("Refusing to replace an unrelated file at the desktop control socket path."); return false;
        }
        QLocalServer::removeServer(path);
    }
    if (!m_server.listen(path)) { error = QStringLiteral("Cannot create the desktop control socket."); return false; }
    connect(&m_server, &QLocalServer::newConnection, this, [this, status] {
        while (auto *socket = m_server.nextPendingConnection()) {
            socket->setParent(this);
            connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QTimer::singleShot(1500, socket, [socket] { socket->abort(); socket->deleteLater(); });
            connect(socket, &QLocalSocket::readyRead, socket, [socket, status] {
                QByteArray command = socket->property("command").toByteArray() + socket->readAll();
                if (command.size() > 128) { socket->abort(); return; }
                socket->setProperty("command", command);
                if (!command.contains('\n') || socket->property("replied").toBool()) return;
                socket->setProperty("replied", true);
                command = command.trimmed();
                QJsonObject response;
                if (command == "status") response = status();
                else if (command == "stop") response = {{QStringLiteral("stopping"), true}};
                else response = {{QStringLiteral("error"), QStringLiteral("Unsupported command.")}};
                socket->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
                socket->disconnectFromServer();
                if (command == "stop") QTimer::singleShot(0, QCoreApplication::instance(), &QCoreApplication::quit);
            });
        }
    });
    return true;
}

QJsonObject DesktopControl::request(const QByteArray &command, QString &error, bool *unavailable)
{
    if (unavailable) *unavailable = false;
    QLocalSocket socket;
    socket.connectToServer(socketPath());
    if (!socket.waitForConnected(1000)) {
        if (unavailable) *unavailable = socket.error() == QLocalSocket::ConnectionRefusedError
            || socket.error() == QLocalSocket::ServerNotFoundError;
        error = QStringLiteral("Cyberdeck v2 is not running for this user."); return {};
    }
    socket.write(command + '\n');
    socket.waitForBytesWritten(500);
    QByteArray response;
    while (!response.contains('\n') && response.size() <= 8192) {
        response += socket.readAll();
        if (response.contains('\n')) break;
        if (!socket.waitForReadyRead(1000)) break;
    }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(response.trimmed(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = QStringLiteral("Desktop control response is unavailable or invalid."); return {};
    }
    return document.object();
}
