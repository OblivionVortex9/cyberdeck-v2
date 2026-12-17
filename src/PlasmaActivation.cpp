#include "PlasmaActivation.h"

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <limits>
#include <unistd.h>

namespace PlasmaActivation {
namespace {
using InstallManager::Options;
using InstallManager::Result;
const QString stockId = QStringLiteral("org.kde.plasma.desktop");
const QString unit = QStringLiteral("plasma-plasmashell.service");
const QString unset = QStringLiteral("__CYBERDECK_KEY_ABSENT_491b3a__");
constexpr qint64 maximumFile = 16 * 1024 * 1024;
const auto privateMode = QFile::ReadOwner | QFile::WriteOwner;
const auto normalMode = privateMode | QFile::ReadGroup | QFile::ReadOther;
const auto modeMask = normalMode | QFile::ExeOwner | QFile::WriteGroup | QFile::ExeGroup | QFile::WriteOther | QFile::ExeOther;
struct Key { QString value; bool present = false; };
struct Receipt {
    QString state, stock, metadataHash, layoutHash;
    Key previousShell, previousTheme;
    bool layoutCreated = false;
    QJsonObject backups;
};
Result fail(const QString &error) { return {false, error}; }
QString hash(const QByteArray &bytes) { return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()); }
bool token(const QString &text) { return QRegularExpression(QStringLiteral("^[A-Za-z0-9_][A-Za-z0-9_.-]{0,127}$")).match(text).hasMatch(); }
QString config(const Options &o, const QString &name) { return QDir(o.configHome).filePath(name); }
QString metadataPath(const Options &o) { return QDir(o.dataHome).filePath(QStringLiteral("plasma/shells/") + shellPackageId() + QStringLiteral("/metadata.json")); }
QString layoutPath(const Options &o, const QString &id) { return config(o, QStringLiteral("plasma-") + id + QStringLiteral("-appletsrc")); }
QString safeFile(const QString &path)
{
    if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path) != path) return QStringLiteral("Unsafe activation path.");
    QString current = QStringLiteral("/");
    const auto parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (int i = 0; i < parts.size(); ++i) {
        current = QDir(current).filePath(parts[i]); const QFileInfo info(current);
        if (info.isSymLink()) return QStringLiteral("Refusing activation symlink: %1").arg(current);
        if (!info.exists()) continue;
        if (i + 1 == parts.size()) {
            if (!info.isFile() || info.ownerId() != uint(geteuid())) return QStringLiteral("Activation file is not a current-user regular file: %1").arg(current);
        } else if (!info.isDir()) return QStringLiteral("Unexpected activation parent: %1").arg(current);
    }
    return {};
}
Result read(const QString &path, QByteArray *bytes, bool missing = false)
{
    const QString error = safeFile(path); if (!error.isEmpty()) return fail(error);
    if (!QFileInfo::exists(path) && missing) { bytes->clear(); return {true, {}}; }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return fail(QStringLiteral("Cannot read activation file: %1").arg(path));
    *bytes = file.read(maximumFile + 1);
    if (file.error() != QFileDevice::NoError || bytes->size() > maximumFile) return fail(QStringLiteral("Activation file is unreadable or exceeds the supported size: %1").arg(path));
    return {true, {}};
}
Result write(const QString &path, const QByteArray &bytes, QFile::Permissions mode)
{
    if (bytes.size()>maximumFile) return fail(QStringLiteral("Activation state exceeds the supported size; no file was written."));
    const QString error = safeFile(path); if (!error.isEmpty()) return fail(error);
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return fail(QStringLiteral("Cannot create activation directory."));
    QSaveFile file(path); file.setDirectWriteFallback(false);
    // Qt 6.4 commit() can miss buffered flush errors; check before publishing.
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(mode) || file.write(bytes) != bytes.size() || !file.flush() || !file.commit())
        return fail(QStringLiteral("Cannot atomically write activation file: %1").arg(path));
    return {true, {}};
}
QByteArray shellMetadata(const QString &stock)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("KPackageStructure"), QStringLiteral("Plasma/Shell")},
        {QStringLiteral("KPlugin"), QJsonObject{{QStringLiteral("Id"), shellPackageId()}, {QStringLiteral("Name"), QStringLiteral("Cyberdeck v2")},
            {QStringLiteral("Version"), QStringLiteral("2.0.0")}, {QStringLiteral("License"), QStringLiteral("MIT")}}},
        {QStringLiteral("X-KDE-ParentApp"), QStringLiteral("org.kde.plasmashell")}, {QStringLiteral("X-Plasma-APIVersion"), QStringLiteral("2")},
        {QStringLiteral("X-Plasma-FallbackPackage"), stock}}).toJson();
}
bool busOwner(const QString &name)
{
    auto query = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameHasOwner"));
    query.setAutoStartService(false); query << name;
    const auto answer = QDBusConnection::sessionBus().call(query, QDBus::Block, 750);
    return answer.type() == QDBusMessage::ReplyMessage && answer.arguments().size() == 1 && answer.arguments()[0].toBool();
}
quint64 busIdentity(const QString &method)
{
    auto query=QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"),QStringLiteral("/org/freedesktop/DBus"),QStringLiteral("org.freedesktop.DBus"),method);
    query.setAutoStartService(false); query << QStringLiteral("org.kde.plasmashell");
    const auto answer=QDBusConnection::sessionBus().call(query,QDBus::Block,750);
    if (answer.type()!=QDBusMessage::ReplyMessage || answer.arguments().size()!=1) return std::numeric_limits<quint64>::max();
    bool ok=false; const auto value=answer.arguments()[0].toULongLong(&ok);
    return ok ? value : std::numeric_limits<quint64>::max();
}
CommandResult nativeRun(const QString &program, const QStringList &arguments)
{
    const QString executable = QStandardPaths::findExecutable(program);
    if (executable.isEmpty()) return {false, {}, QStringLiteral("Missing native Plasma tool: %1").arg(program)};
    QProcess process; auto environment = QProcessEnvironment::systemEnvironment();
    if (program != QStringLiteral("systemctl")) environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    process.setProcessEnvironment(environment); process.start(executable, arguments);
    if (!process.waitForStarted(1500)) return {false, {}, QStringLiteral("Cannot start %1").arg(program)};
    QElapsedTimer elapsed; elapsed.start(); QByteArray output, errors;
    const int limitMs = program == QStringLiteral("systemctl") ? 15000 : 5000;
    while (process.state() != QProcess::NotRunning && elapsed.elapsed() < limitMs) {
        process.waitForFinished(50); output += process.readAllStandardOutput(); errors += process.readAllStandardError();
        if (output.size() > 65536 || errors.size() > 65536) break;
    }
    if (process.state() != QProcess::NotRunning) { process.kill(); process.waitForFinished(1500); return {false, {}, QStringLiteral("Native Plasma operation timed out or exceeded its output limit: %1").arg(program)}; }
    output += process.readAllStandardOutput(); errors += process.readAllStandardError();
    if (output.size() > 65536 || errors.size() > 65536) return {false, {}, QStringLiteral("Native Plasma output exceeded its limit.")};
    const bool ok = process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0;
    return {ok, output, ok ? QString() : QStringLiteral("Native Plasma operation failed: %1 (exit %2)").arg(program).arg(process.exitCode())};
}
Result nativeSession(const Options &paths)
{
    const auto desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(QLatin1Char(':'), Qt::SkipEmptyParts);
    if (!desktops.contains(QStringLiteral("KDE"), Qt::CaseInsensitive) || InstallManager::isGnomeDesktop(qEnvironmentVariable("XDG_CURRENT_DESKTOP")))
        return fail(QStringLiteral("Taskbar activation requires a running Plasma 6 session; this desktop keeps its existing taskbar."));
    Options defaults; auto resolved = InstallManager::resolveOptions({}, &defaults); if (!resolved.ok) return resolved;
    if (paths.dataHome != defaults.dataHome || paths.configHome != defaults.configHome)
        return fail(QStringLiteral("Activation roots must match the running desktop's XDG data and config directories."));
    QFile cgroup(QStringLiteral("/proc/self/cgroup"));
    if (cgroup.open(QIODevice::ReadOnly) && cgroup.readAll().contains("plasma-plasmashell.service"))
        return fail(QStringLiteral("Run activation from a terminal or app outside the plasmashell service."));
    for (const auto &tool : {QStringLiteral("kreadconfig6"), QStringLiteral("kwriteconfig6"), QStringLiteral("plasma-apply-desktoptheme"), QStringLiteral("systemctl"),QStringLiteral("plasmashell")})
        if (QStandardPaths::findExecutable(tool).isEmpty()) return fail(QStringLiteral("Missing native Plasma 6 tool: %1").arg(tool));
    if (!busOwner(QStringLiteral("org.freedesktop.systemd1"))) return fail(QStringLiteral("The existing systemd user session is unavailable; no service was started."));
    const auto version=nativeRun(QStringLiteral("plasmashell"),{QStringLiteral("--version")});
    if (!version.ok || !QRegularExpression(QStringLiteral("^plasmashell 6\\.[0-9]+(?:\\.[0-9]+)?(?:\\s|$)")).match(QString::fromUtf8(version.output).trimmed()).hasMatch())
        return fail(QStringLiteral("Taskbar activation supports Plasma 6; the installed shell version was not verified."));
    const auto property=[&](const QString &name) { return nativeRun(QStringLiteral("systemctl"),{QStringLiteral("--user"),QStringLiteral("show"),QStringLiteral("--property=")+name,QStringLiteral("--value"),unit}); };
    const auto loaded=property(QStringLiteral("LoadState")), executable=property(QStringLiteral("ExecStart")), active=property(QStringLiteral("ActiveState"));
    if (!loaded.ok || loaded.output.trimmed()!="loaded" || !executable.ok || !executable.output.contains("plasmashell")
        || executable.output.contains("--shell-plugin") || QRegularExpression(QStringLiteral("(?:^|\\s)-p")).match(QString::fromUtf8(executable.output)).hasMatch())
        return fail(QStringLiteral("The existing Plasma user unit is missing or forces a custom shell; it was not changed."));
    if (!active.ok) return fail(active.error);
    if (active.output.trimmed()=="active") {
        const auto pid=property(QStringLiteral("MainPID")); bool ok=false; const auto mainPid=pid.output.trimmed().toULongLong(&ok);
        if (!pid.ok || !ok || mainPid<2 || busIdentity(QStringLiteral("GetConnectionUnixProcessID"))!=mainPid
            || busIdentity(QStringLiteral("GetConnectionUnixUser"))!=quint64(geteuid()))
            return fail(QStringLiteral("The Plasma bus owner does not match this user's existing Plasma service."));
        const QString process=QStringLiteral("/proc/%1/").arg(mainPid);
        const QString runningExecutable=QFileInfo(process+QStringLiteral("exe")).canonicalFilePath();
        if (runningExecutable.isEmpty() || runningExecutable!=QFileInfo(QStandardPaths::findExecutable(QStringLiteral("plasmashell"))).canonicalFilePath())
            return fail(QStringLiteral("The running Plasma executable does not match the verified Plasma 6 tool."));
        QFile commandLine(process+QStringLiteral("cmdline"));
        if (!commandLine.open(QIODevice::ReadOnly)) return fail(QStringLiteral("Cannot verify the running Plasma command line."));
        const auto arguments=commandLine.read(65537);
        if (arguments.isEmpty() || arguments.size()>65536) return fail(QStringLiteral("The running Plasma command line is unavailable or exceeds its limit."));
        for (const auto &argument : arguments.split('\0'))
            if (argument.startsWith("-p") || argument.startsWith("--shell-plugin"))
                return fail(QStringLiteral("The running Plasma process forces a shell package; its selections were preserved."));
    } else if (!QFileInfo::exists(receiptPath(paths.prefix))) {
        return fail(QStringLiteral("No running Plasma user service was found; packages remain inactive."));
    }
    return {true, {}};
}
Runtime resolvedRuntime(const Runtime &input)
{
    Runtime r = input;
    if (!r.checkSession) r.checkSession = nativeSession;
    if (!r.run) r.run = nativeRun;
    if (!r.dataLocations) r.dataLocations = [] { return QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation); };
    if (!r.waitForShell) r.waitForShell = [] {
        QElapsedTimer elapsed; elapsed.start();
        while (elapsed.elapsed() < 10000) { if (busOwner(QStringLiteral("org.kde.plasmashell"))) return Result{true, {}}; QThread::msleep(100); }
        return fail(QStringLiteral("Plasma did not regain its session-bus name within its startup deadline."));
    };
    return r;
}
Result command(const Runtime &r, const QString &program, const QStringList &args)
{
    const auto result = r.run(program, args); return {result.ok, result.error};
}
Result getKey(const Runtime &r, const Options &o, bool shell, Key *key)
{
    const auto result = r.run(QStringLiteral("kreadconfig6"), {QStringLiteral("--file"), config(o, shell ? QStringLiteral("plasmashellrc") : QStringLiteral("plasmarc")),
        QStringLiteral("--group"), shell ? QStringLiteral("Shell") : QStringLiteral("Theme"), QStringLiteral("--key"), shell ? QStringLiteral("ShellPackage") : QStringLiteral("name"),
        QStringLiteral("--default"), unset});
    if (!result.ok) return fail(result.error);
    const QString value = QString::fromUtf8(result.output).trimmed(); key->present = value != unset;
    key->value = key->present ? value : shell ? stockId : QStringLiteral("default");
    return token(key->value) ? Result{true, {}} : fail(QStringLiteral("Current Plasma shell/style identifier is unsupported."));
}
Result setKey(const Runtime &r, const Options &o, bool shell, const Key &key)
{
    QStringList args{QStringLiteral("--file"), config(o, shell ? QStringLiteral("plasmashellrc") : QStringLiteral("plasmarc")),
        QStringLiteral("--group"), shell ? QStringLiteral("Shell") : QStringLiteral("Theme"), QStringLiteral("--key"), shell ? QStringLiteral("ShellPackage") : QStringLiteral("name")};
    args.append(key.present ? key.value : QStringLiteral("--delete"));
    return command(r, QStringLiteral("kwriteconfig6"), args);
}
Result service(const Runtime &r, const QString &action) { return command(r, QStringLiteral("systemctl"), {QStringLiteral("--user"), action, unit}); }
Result activeState(const Runtime &r, const QString &expected)
{
    const auto state = r.run(QStringLiteral("systemctl"), {QStringLiteral("--user"), QStringLiteral("show"), QStringLiteral("--property=ActiveState"), QStringLiteral("--value"), unit});
    if (!state.ok || QString::fromUtf8(state.output).trimmed() != expected)
        return fail(QStringLiteral("The existing Plasma user service is not %1; no substitute service is created.").arg(expected));
    return {true, {}};
}
Result stoppedState(const Runtime &r)
{
    const auto state=r.run(QStringLiteral("systemctl"),{QStringLiteral("--user"),QStringLiteral("show"),QStringLiteral("--property=ActiveState"),QStringLiteral("--value"),unit});
    const auto value=QString::fromUtf8(state.output).trimmed();
    // A successful STOP leaves a rate-limited or crashed service in 'failed'.
    // Both values mean no running shell can overwrite its flushed layout.
    if (!state.ok || (value!=QStringLiteral("inactive") && value!=QStringLiteral("failed")))
        return fail(QStringLiteral("The existing Plasma service did not reach a stopped state."));
    return {true,{}};
}
Result startRestoredSelection(const Runtime &r)
{
    const auto started=service(r,QStringLiteral("start"));
    if (started.ok) return started;
    const auto result=r.run(QStringLiteral("systemctl"),{QStringLiteral("--user"),QStringLiteral("show"),QStringLiteral("--property=Result"),QStringLiteral("--value"),unit});
    if (!result.ok || result.output.trimmed()!="start-limit-hit") return started;
    // This path is called only after restoring the still-owned selections.
    // Reset exactly this known unit once, never the requested v2 target start,
    // unrelated failures, the global policy, or a repeated crash/readiness loop.
    const auto reset=service(r,QStringLiteral("reset-failed"));
    if (!reset.ok) return fail(QStringLiteral("Plasma recovery was rate-limited; the unit-specific reset failed. ")+reset.message);
    const auto retried=service(r,QStringLiteral("start"));
    if (!retried.ok) return fail(QStringLiteral("Plasma recovery was rate-limited; one unit-specific reset/start attempt failed. ")+retried.message);
    return {true,QStringLiteral("Plasma recovery encountered start-limit-hit; reset only plasma-plasmashell.service once and started the restored selection.")};
}
Result stockShell(const Runtime &r, const Options &o, bool native, QString *stock)
{
    for (const auto &location : r.dataLocations()) {
        const QString candidate = QFileInfo(QDir(location).filePath(QStringLiteral("plasma/shells/") + stockId)).canonicalFilePath();
        if (candidate.isEmpty() || candidate == o.dataHome || candidate.startsWith(o.dataHome + QLatin1Char('/'))) continue;
        if (native && (candidate.startsWith(QDir::homePath() + QLatin1Char('/')) || QFileInfo(candidate).ownerId() != 0)) continue;
        QFile metadata(QDir(candidate).filePath(QStringLiteral("metadata.json")));
        if (!metadata.open(QIODevice::ReadOnly)) continue;
        const auto bytes = metadata.read(1024 * 1024 + 1); if (bytes.size() > 1024 * 1024) continue;
        const auto object = QJsonDocument::fromJson(bytes).object();
        if (object.value(QStringLiteral("KPackageStructure")).toString() != QStringLiteral("Plasma/Shell")
            || object.value(QStringLiteral("KPlugin")).toObject().value(QStringLiteral("Id")).toString() != stockId) continue;
        bool valid = true;
        for (const auto &name : {QStringLiteral("contents/views/Panel.qml"), QStringLiteral("contents/views/Desktop.qml"), QStringLiteral("contents/configuration/PanelConfiguration.qml")}) {
            const QFileInfo file(QDir(candidate).filePath(name));
            if (!file.isFile() || !file.isReadable() || !file.canonicalFilePath().startsWith(candidate + QLatin1Char('/'))) valid = false;
        }
        if (valid) { *stock = candidate; return {true, {}}; }
    }
    return fail(QStringLiteral("No supported stock system Plasma shell was found; user overrides were excluded."));
}
Result saveReceipt(const Options &o, const Receipt &receipt)
{
    const auto key = [](const Key &k) { return QJsonObject{{QStringLiteral("value"), k.value}, {QStringLiteral("present"), k.present}}; };
    const QJsonObject object{{QStringLiteral("schemaVersion"), 1}, {QStringLiteral("prefix"), o.prefix}, {QStringLiteral("dataHome"), o.dataHome},
        {QStringLiteral("configHome"), o.configHome}, {QStringLiteral("state"), receipt.state}, {QStringLiteral("stockShell"), receipt.stock},
        {QStringLiteral("metadataPath"), metadataPath(o)}, {QStringLiteral("metadataHash"), receipt.metadataHash},
        {QStringLiteral("layoutPath"), layoutPath(o, shellPackageId())}, {QStringLiteral("layoutHash"), receipt.layoutHash},
        {QStringLiteral("layoutCreated"), receipt.layoutCreated}, {QStringLiteral("previousShell"), key(receipt.previousShell)},
        {QStringLiteral("previousTheme"), key(receipt.previousTheme)}, {QStringLiteral("configBackups"), receipt.backups}};
    return write(receiptPath(o.prefix), QJsonDocument(object).toJson(), privateMode);
}
Result loadReceipt(const Options &o, Receipt *receipt)
{
    QByteArray bytes; auto result = read(receiptPath(o.prefix), &bytes); if (!result.ok) return result;
    if ((QFile::permissions(receiptPath(o.prefix)) & modeMask) != privateMode) return fail(QStringLiteral("Activation receipt permissions changed; preserved for review."));
    const auto object = QJsonDocument::fromJson(bytes).object();
    const auto validKey=[](const QJsonValue &value) { const auto entry=value.toObject(); return value.isObject() && entry.size()==2 && entry.value(QStringLiteral("value")).isString() && entry.value(QStringLiteral("present")).isBool(); };
    if (!validKey(object.value(QStringLiteral("previousShell"))) || !validKey(object.value(QStringLiteral("previousTheme"))))
        return fail(QStringLiteral("Activation receipt key records are invalid; no settings were changed."));
    const auto key = [](const QJsonObject &entry) { return Key{entry.value(QStringLiteral("value")).toString(), entry.value(QStringLiteral("present")).toBool()}; };
    receipt->state = object.value(QStringLiteral("state")).toString(); receipt->stock = object.value(QStringLiteral("stockShell")).toString();
    receipt->metadataHash = object.value(QStringLiteral("metadataHash")).toString(); receipt->layoutHash = object.value(QStringLiteral("layoutHash")).toString();
    receipt->layoutCreated = object.value(QStringLiteral("layoutCreated")).toBool(); receipt->backups = object.value(QStringLiteral("configBackups")).toObject();
    receipt->previousShell = key(object.value(QStringLiteral("previousShell")).toObject()); receipt->previousTheme = key(object.value(QStringLiteral("previousTheme")).toObject());
    bool backupsValid=receipt->backups.size()==2;
    for (const auto &name : {QStringLiteral("plasmarc"),QStringLiteral("plasmashellrc")}) {
        const auto value=receipt->backups.value(name); const auto backup=value.toObject();
        const auto encoded=backup.value(QStringLiteral("base64")).toString().toLatin1();
        if (!value.isObject() || backup.size()!=2 || !backup.value(QStringLiteral("existed")).isBool() || !backup.value(QStringLiteral("base64")).isString()
            || QByteArray::fromBase64(encoded).toBase64()!=encoded) backupsValid=false;
    }
    if (object.size() != 14 || !backupsValid || !object.value(QStringLiteral("layoutCreated")).isBool() || !object.value(QStringLiteral("layoutHash")).isString()
        || (!receipt->layoutHash.isEmpty() && !QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(receipt->layoutHash).hasMatch())
        || object.value(QStringLiteral("schemaVersion")).toInt() != 1 || object.value(QStringLiteral("prefix")).toString() != o.prefix
        || object.value(QStringLiteral("dataHome")).toString() != o.dataHome || object.value(QStringLiteral("configHome")).toString() != o.configHome
        || object.value(QStringLiteral("metadataPath")).toString() != metadataPath(o) || object.value(QStringLiteral("layoutPath")).toString() != layoutPath(o, shellPackageId())
        || !QStringList{QStringLiteral("prepared"),QStringLiteral("applied"),QStringLiteral("reverting")}.contains(receipt->state)
        || receipt->previousShell.value != stockId || !token(receipt->previousTheme.value)
        || !QDir::isAbsolutePath(receipt->stock) || receipt->metadataHash != hash(shellMetadata(receipt->stock)))
        return fail(QStringLiteral("Invalid activation receipt or mismatched roots; no settings were changed."));
    return {true, {}};
}
Result verifyMetadata(const Options &o, const Receipt &receipt)
{
    const auto error=safeFile(metadataPath(o)); if (!error.isEmpty()) return fail(error);
    if (!QFileInfo::exists(metadataPath(o)) && !QFileInfo(metadataPath(o)).isSymLink()) return {true, {}};
    QByteArray bytes; auto result = read(metadataPath(o), &bytes); if (!result.ok) return result;
    if (hash(bytes) != receipt.metadataHash || (QFile::permissions(metadataPath(o)) & modeMask)!=normalMode)
        return fail(QStringLiteral("Generated shell metadata was modified; preserved with its recovery receipt."));
    return {true,{}};
}
Result removeMetadata(const Options &o, const Receipt &receipt)
{
    auto verified=verifyMetadata(o,receipt); if (!verified.ok) return verified;
    if (!QFileInfo::exists(metadataPath(o))) {
        QDir().rmdir(QFileInfo(metadataPath(o)).absolutePath());
        return {true,{}};
    }
    if (!QFile::remove(metadataPath(o))) return fail(QStringLiteral("Cannot remove generated shell metadata."));
    QDir().rmdir(QFileInfo(metadataPath(o)).absolutePath()); return {true, {}};
}
Result restore(const Options &o, const Runtime &r, Receipt receipt, bool rollback)
{
    // A failed final receipt write must not prevent recovery. The previously
    // committed prepared/applied receipt already contains all recovery inputs.
    receipt.state = QStringLiteral("reverting"); saveReceipt(o, receipt);
    const auto recoveryError = [&](const Result &cause) {
        const auto started = service(r,QStringLiteral("start"));
        const auto ready = started.ok ? r.waitForShell() : started;
        return fail(cause.message + (ready.ok ? QStringLiteral(" Plasma was started; recovery receipt retained.")
            : QStringLiteral(" Plasma recovery still needs attention; receipt retained. ") + ready.message));
    };
    auto result = service(r,QStringLiteral("stop")); if (!result.ok) return recoveryError(result);
    result = stoppedState(r); if (!result.ok) return recoveryError(result);
    Key currentShell, currentTheme; result = getKey(r,o,true,&currentShell); if (!result.ok) return recoveryError(result);
    result = getKey(r,o,false,&currentTheme); if (!result.ok) return recoveryError(result);
    if (currentShell.value == shellPackageId()) { result = setKey(r,o,true,receipt.previousShell); if (!result.ok) return recoveryError(result); }
    if (currentTheme.value == InstallManager::plasmaThemeId()) {
        result = command(r,QStringLiteral("plasma-apply-desktoptheme"),{receipt.previousTheme.value}); if (!result.ok) return recoveryError(result);
        if (!receipt.previousTheme.present) { result = setKey(r,o,false,receipt.previousTheme); if (!result.ok) return recoveryError(result); }
    }
    // Even an interrupted transaction must leave the original existing service
    // running. This never creates another panel or changes application pins.
    result = startRestoredSelection(r);
    if (!result.ok) return fail(result.message+QStringLiteral(" Recovery receipt retained; no further automatic start was attempted."));
    const QString recoveryNote=result.message;
    result = r.waitForShell();
    if (!result.ok) return fail(result.message+QStringLiteral(" Recovery receipt retained; no restart loop was attempted."));
    Key restored; result = getKey(r,o,true,&restored); if (!result.ok) return result;
    if (restored.value == shellPackageId()) return fail(QStringLiteral("Plasma still selects v2; recovery receipt retained."));
    result = removeMetadata(o,receipt); if (!result.ok) return result;
    if (rollback && receipt.layoutCreated && !receipt.layoutHash.isEmpty()) {
        QByteArray bytes; const auto layout = read(layoutPath(o,shellPackageId()), &bytes, true);
        if (layout.ok && hash(bytes) == receipt.layoutHash) QFile::remove(layoutPath(o,shellPackageId()));
    }
    if (!QFile::remove(receiptPath(o.prefix))) return fail(QStringLiteral("Restored desktop settings, but could not retire the activation receipt."));
    return {true, QStringLiteral("Restored still-owned Plasma selections. Later user choices and the v2 layout were preserved; v1 files were untouched.")
        +(recoveryNote.isEmpty() ? QString() : QLatin1Char(' ')+recoveryNote)};
}
Result inspect(const Options &o, const Runtime &r, bool native, Receipt *receipt)
{
    auto result = r.checkSession(o); if (!result.ok) return result;
    result = activeState(r,QStringLiteral("active")); if (!result.ok) return result;
    result = r.waitForShell(); if (!result.ok) return result;
    result = stockShell(r,o,native,&receipt->stock); if (!result.ok) return result;
    result = getKey(r,o,true,&receipt->previousShell); if (!result.ok) return result;
    result = getKey(r,o,false,&receipt->previousTheme); if (!result.ok) return result;
    if (receipt->previousShell.value != stockId)
        return fail(QStringLiteral("The current custom shell package is unsupported. Its layout and settings were preserved."));
    for (const auto &path : {metadataPath(o),layoutPath(o,shellPackageId()),layoutPath(o,stockId),config(o,QStringLiteral("plasmarc")),config(o,QStringLiteral("plasmashellrc"))}) {
        const auto error = safeFile(path); if (!error.isEmpty()) return fail(error);
    }
    if (QFileInfo::exists(QFileInfo(metadataPath(o)).absolutePath())) return fail(QStringLiteral("An unowned v2 shell package already exists; it was preserved."));
    QByteArray original; result = read(layoutPath(o,stockId),&original); if (!result.ok || original.isEmpty()) return fail(QStringLiteral("Current Plasma layout is unavailable; no blank replacement panel will be created."));
    receipt->metadataHash = hash(shellMetadata(receipt->stock)); receipt->state = QStringLiteral("prepared");
    for (const auto &name : {QStringLiteral("plasmarc"),QStringLiteral("plasmashellrc")}) {
        QByteArray bytes; result = read(config(o,name),&bytes,true); if (!result.ok) return result;
        receipt->backups.insert(name,QJsonObject{{QStringLiteral("existed"),QFileInfo::exists(config(o,name))}, {QStringLiteral("base64"),QString::fromLatin1(bytes.toBase64())}});
    }
    return {true,{}};
}
} // namespace

QString shellPackageId() { return QStringLiteral("org.desktopmonitor.cyberdeckv2"); }
QString receiptPath(const QString &prefix) { return QDir(prefix).filePath(QStringLiteral(".desktop-monitor-plasma-activation.json")); }

Result plan(const Options &options, const Runtime &input)
{
    Options o; auto result = InstallManager::verifyInstallation(options,&o); if (!result.ok) return result;
    const auto r = resolvedRuntime(input); result = r.checkSession(o);
    if (!result.ok) return {true,QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("supported"),false},{QStringLiteral("reason"),result.message}}).toJson(QJsonDocument::Compact))};
    if (QFileInfo::exists(receiptPath(o.prefix)) || QFileInfo(receiptPath(o.prefix)).isSymLink()) return status(o,input);
    Receipt receipt; result = inspect(o,r,!input.dataLocations,&receipt); if (!result.ok) return result;
    return {true,QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("supported"),true}, {QStringLiteral("state"),QStringLiteral("ready")},
        {QStringLiteral("previousShell"),receipt.previousShell.value}, {QStringLiteral("previousTheme"),receipt.previousTheme.value},
        {QStringLiteral("stockShell"),receipt.stock}, {QStringLiteral("shellMetadata"),metadataPath(o)}, {QStringLiteral("layout"),layoutPath(o,shellPackageId())},
        {QStringLiteral("reuseLayout"),QFileInfo::exists(layoutPath(o,shellPackageId()))}}).toJson(QJsonDocument::Compact))};
}

Result activate(const Options &options, const Runtime &input)
{
    Options o; auto result = InstallManager::verifyInstallation(options,&o); if (!result.ok) return result;
    const auto r = resolvedRuntime(input); result = r.checkSession(o); if (!result.ok) return result;
    const auto receiptError = safeFile(receiptPath(o.prefix)); if (!receiptError.isEmpty()) return fail(receiptError);
    QLockFile lock(QDir(o.prefix).filePath(QStringLiteral(".desktop-monitor-install.lock"))); lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return fail(QStringLiteral("Another v2 installation or activation operation is running."));
    result=InstallManager::verifyInstallation(o,nullptr); if (!result.ok) return result;
    if (QFileInfo::exists(receiptPath(o.prefix))) {
        Receipt receipt; result = loadReceipt(o,&receipt); if (!result.ok) return result;
        Key shell,theme; result=getKey(r,o,true,&shell); if (!result.ok) return result; result=getKey(r,o,false,&theme); if (!result.ok) return result;
        QByteArray bytes; const auto metadata = read(metadataPath(o),&bytes);
        if (receipt.state == QStringLiteral("applied") && shell.value == shellPackageId() && theme.value == InstallManager::plasmaThemeId()
            && metadata.ok && hash(bytes) == receipt.metadataHash) {
            result=verifyMetadata(o,receipt); if (!result.ok) return result;
            result=activeState(r,QStringLiteral("active")); if (!result.ok) return result;
            result=r.waitForShell(); if (!result.ok) return result;
            return {true,QStringLiteral("V2 Plasma integration is already active; existing layout was preserved.")};
        }
        return fail(QStringLiteral("An activation receipt is active or unresolved. Run revert-plasma before starting a new activation."));
    }
    Receipt receipt; result = inspect(o,r,!input.dataLocations,&receipt); if (!result.ok) return result;
    result = saveReceipt(o,receipt); if (!result.ok) return result;
    const auto rollback = [&](const Result &error) {
        const auto restored = restore(o,r,receipt,true);
        return fail(error.message + (restored.ok ? QStringLiteral(" Changes were rolled back and Plasma was started. ")+restored.message
            : QStringLiteral(" Recovery is incomplete; the private receipt and helper were retained. ") + restored.message));
    };
    result = write(metadataPath(o),shellMetadata(receipt.stock),normalMode); if (!result.ok) return rollback(result);
    result = command(r,QStringLiteral("plasma-apply-desktoptheme"),{InstallManager::plasmaThemeId()}); if (!result.ok) return rollback(result);
    result = service(r,QStringLiteral("stop")); if (!result.ok) return rollback(result);
    result = stoppedState(r); if (!result.ok) return rollback(result);
    const auto layoutError=safeFile(layoutPath(o,shellPackageId())); if (!layoutError.isEmpty()) return rollback(fail(layoutError));
    if (!QFileInfo::exists(layoutPath(o,shellPackageId()))) {
        QByteArray latest; result = read(layoutPath(o,stockId),&latest); if (!result.ok || latest.isEmpty()) return rollback(fail(QStringLiteral("The flushed original layout is unavailable.")));
        result = write(layoutPath(o,shellPackageId()),latest,privateMode); if (!result.ok) return rollback(result);
        receipt.layoutCreated=true; receipt.layoutHash=hash(latest); result=saveReceipt(o,receipt); if (!result.ok) return rollback(result);
    }
    result=setKey(r,o,true,{shellPackageId(),true}); if (!result.ok) return rollback(result);
    result=service(r,QStringLiteral("start")); if (!result.ok) return rollback(result);
    result=r.waitForShell(); if (!result.ok) return rollback(result);
    Key selectedShell,selectedTheme; result=getKey(r,o,true,&selectedShell); if (!result.ok) return rollback(result);
    result=getKey(r,o,false,&selectedTheme); if (!result.ok) return rollback(result);
    if (selectedShell.value != shellPackageId() || selectedTheme.value != InstallManager::plasmaThemeId())
        return rollback(fail(QStringLiteral("Plasma selections did not match the activation transaction.")));
    receipt.state=QStringLiteral("applied"); result=saveReceipt(o,receipt); if (!result.ok) return rollback(result);
    return {true,QStringLiteral("Activated the v2 Plasma shell and hologram style using the existing panel layout. V1 files were untouched and the original layout was preserved.")};
}

Result status(const Options &options, const Runtime &input)
{
    Options o; auto result=InstallManager::resolveOptions(options,&o); if (!result.ok) return result;
    const auto r=resolvedRuntime(input); const auto supported=r.checkSession(o);
    QJsonObject object{{QStringLiteral("supported"),supported.ok},{QStringLiteral("reason"),supported.message},
        {QStringLiteral("state"),QStringLiteral("inactive")},{QStringLiteral("receipt"),false}};
    if (QFileInfo::exists(receiptPath(o.prefix)) || QFileInfo(receiptPath(o.prefix)).isSymLink()) {
        Receipt receipt; result=loadReceipt(o,&receipt); if (!result.ok) return result;
        object.insert(QStringLiteral("state"),receipt.state); object.insert(QStringLiteral("receipt"),true);
        const auto active=activeState(r,QStringLiteral("active")); object.insert(QStringLiteral("serviceActive"),active.ok);
        object.insert(QStringLiteral("metadataVerified"),verifyMetadata(o,receipt).ok);
        Key shell,theme; result=getKey(r,o,true,&shell); if (!result.ok) return result; result=getKey(r,o,false,&theme); if (!result.ok) return result;
        object.insert(QStringLiteral("shellSelected"),shell.value==shellPackageId()); object.insert(QStringLiteral("themeSelected"),theme.value==InstallManager::plasmaThemeId());
    }
    return {true,QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact))};
}

Result revert(const Options &options, const Runtime &input)
{
    Options o; auto result=InstallManager::resolveOptions(options,&o); if (!result.ok) return result;
    const auto error=safeFile(receiptPath(o.prefix)); if (!error.isEmpty()) return fail(error);
    if (!QFileInfo::exists(receiptPath(o.prefix))) return {true,QStringLiteral("No owned Plasma activation needs reverting.")};
    const auto r=resolvedRuntime(input); result=r.checkSession(o); if (!result.ok) return result;
    QLockFile lock(QDir(o.prefix).filePath(QStringLiteral(".desktop-monitor-install.lock"))); lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return fail(QStringLiteral("Another v2 installation or activation operation is running."));
    Receipt receipt; result=loadReceipt(o,&receipt); if (!result.ok) return result;
    result=verifyMetadata(o,receipt); if (!result.ok) return result;
    // The shared recovery path stops first, flushes the v2 user's layout and
    // guarantees a START attempt on every later failure.
    return restore(o,r,receipt,false);
}
} // namespace PlasmaActivation
