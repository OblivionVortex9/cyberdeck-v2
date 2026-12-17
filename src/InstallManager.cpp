#include "InstallManager.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <memory>
#include <vector>
#include <unistd.h>

namespace InstallManager {
namespace {
const QString manifestName = QStringLiteral(".desktop-monitor-manifest.json");
const QFile::Permissions modeMask = QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
    | QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup
    | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;

struct Item {
    QString path;
    QByteArray data;
    QString hash;
    QFile::Permissions mode;
};
struct Manifest {
    int schema = 0;
    QList<Item> items;
    bool gnome = false;
};
struct Action { Item item; bool remove = false; };

Result failure(const QString &message) { return {false, message}; }
QString digest(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}
bool hasControls(const QString &value)
{
    for (const QChar ch : value) {
        if (ch.unicode() < 32 || ch.unicode() == 127) return true;
    }
    return false;
}
QString cleanPath(const QString &path)
{
    return path.isEmpty() || !QDir::isAbsolutePath(path) || hasControls(path)
        ? QString() : QDir::cleanPath(path);
}
QString boundPath(const QString &path)
{
    const QString clean = cleanPath(path);
    if (clean.isEmpty()) return {};
    QString parent = QFileInfo(clean).absolutePath();
    QString suffix = QFileInfo(clean).fileName();
    while (!QFileInfo::exists(parent) && !QFileInfo(parent).isSymbolicLink()
           && parent != QStringLiteral("/")) {
        suffix = QFileInfo(parent).fileName() + QLatin1Char('/') + suffix;
        parent = QFileInfo(parent).absolutePath();
    }
    const QString canonicalParent = QFileInfo(parent).canonicalFilePath();
    return canonicalParent.isEmpty() ? clean : QDir(canonicalParent).filePath(suffix);
}
Options resolved(const Options &options)
{
    const QString home = QDir::homePath();
    return {boundPath(options.prefix.isEmpty() ? defaultPrefix(home) : options.prefix),
            boundPath(options.dataHome.isEmpty()
                          ? defaultDataHome(home, qEnvironmentVariable("XDG_DATA_HOME")) : options.dataHome),
            boundPath(options.configHome.isEmpty()
                          ? defaultConfigHome(home, qEnvironmentVariable("XDG_CONFIG_HOME")) : options.configHome)};
}
QString checkPath(const QString &path, bool file)
{
    QString current = QStringLiteral("/");
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (int i = 0; i < parts.size(); ++i) {
        current = QDir(current).filePath(parts.at(i));
        const QFileInfo info(current);
        if (info.isSymbolicLink()) return QStringLiteral("Refusing symbolic link: %1").arg(current);
        if (!info.exists()) continue;
        const bool lastFile = file && i == parts.size() - 1;
        if (lastFile ? !info.isFile() : !info.isDir())
            return QStringLiteral("Unexpected file type: %1").arg(current);
        if (lastFile && info.ownerId() != uint(geteuid()))
            return QStringLiteral("File belongs to another user: %1").arg(current);
    }
    return {};
}
QString checkOptions(const Options &options)
{
    for (const QString &path : {options.prefix, options.dataHome, options.configHome}) {
        if (path.isEmpty() || path == QStringLiteral("/"))
            return QStringLiteral("Prefix, data home and config home must be absolute, non-root paths without control characters.");
        const QString error = checkPath(path, false);
        if (!error.isEmpty()) return error;
    }
    return {};
}
bool readFile(const QString &path, QByteArray *data)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    *data = file.readAll();
    return file.error() == QFileDevice::NoError;
}
QFile::Permissions normalMode(bool executable)
{
    QFile::Permissions mode = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther;
    if (executable) mode |= QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther;
    return mode;
}
QJsonObject record(const Item &item, const QString &path)
{
    return {{QStringLiteral("path"), path}, {QStringLiteral("sha256"), item.hash},
            {QStringLiteral("permissions"), int(item.mode)}};
}
bool parseRecord(const QJsonObject &object, const QString &expectedPath, bool executable, Item *item)
{
    static const QRegularExpression hashPattern(QStringLiteral("^[0-9a-f]{64}$"));
    const int permissions = object.value(QStringLiteral("permissions")).toInt(-1);
    if (object.size() != 3 || object.value(QStringLiteral("path")).toString() != expectedPath
        || !hashPattern.match(object.value(QStringLiteral("sha256")).toString()).hasMatch()
        || permissions != int(normalMode(executable))) return false;
    item->hash = object.value(QStringLiteral("sha256")).toString();
    item->mode = QFile::Permissions(permissions);
    return true;
}
QStringList legacyPayloads()
{
    // Never derive this from the native list: deployed schema-1 installations
    // have exactly these seven files, including the retired application icon.
    return {QStringLiteral("bin/desktop-monitor-v2"), QStringLiteral("bin/desktop-monitor-storage-probe"),
            QStringLiteral("bin/desktop-monitor-sensor-probe"), QStringLiteral("bin/desktop-monitor-gpu-probe"),
            QStringLiteral("bin/desktop-monitor-workspace-probe"), QStringLiteral("bin/desktop-monitor-manage"),
            QStringLiteral("share/icons/hicolor/scalable/apps/org.desktopmonitor.DesktopMonitorV2.svg")};
}
QStringList schemaTwoPayloads()
{
    // Schema 2 is already deployed. Keep its exact eight-file contract when
    // adding optional native packages to newer installations.
    QStringList files = legacyPayloads();
    files.removeLast();
    const QString base = QStringLiteral("share/gnome-shell/extensions/") + gnomeExtensionId() + QLatin1Char('/');
    files.append(base + QStringLiteral("extension.js"));
    files.append(base + QStringLiteral("metadata.json"));
    return files;
}
QStringList schemaThreePlasmaPayloads()
{
    // Deployed schema 3 has exactly thirteen Plasma package files. Future
    // packages must not expand its ownership allowlist retroactively.
    const QString theme = QStringLiteral("share/plasma/desktoptheme/cyberdeck-v2-hologram/");
    const QString panel = QStringLiteral("share/plasma/layout-templates/org.desktopmonitor.CyberdeckV2.Panel/");
    return {theme+QStringLiteral("metadata.json"),theme+QStringLiteral("colors"),theme+QStringLiteral("plasmarc"),
        theme+QStringLiteral("NOTICE.txt"),theme+QStringLiteral("LICENSE.txt"),theme+QStringLiteral("widgets/panel-background.svg"),
        theme+QStringLiteral("widgets/tasks.svg"),theme+QStringLiteral("solid/widgets/panel-background.svg"),theme+QStringLiteral("opaque/widgets/panel-background.svg"),
        panel+QStringLiteral("metadata.json"),panel+QStringLiteral("NOTICE.txt"),panel+QStringLiteral("LICENSE.txt"),panel+QStringLiteral("contents/layout.js")};
}
QStringList schemaThreePayloads()
{
    return schemaTwoPayloads()+schemaThreePlasmaPayloads();
}
QStringList schemaFourPayloads()
{
    // Freeze deployed schema-4 ownership independently of future payloads.
    QStringList files = schemaThreePayloads();
    const QString base=QStringLiteral("share/gnome-shell/extensions/")+gnomeExtensionId()+QLatin1Char('/');
    for (const auto &name : {QStringLiteral("taskbar.js"),QStringLiteral("stylesheet.css"),QStringLiteral("hologram.svg")}) files.append(base+name);
    return files;
}
QStringList legacyIntegrationNames()
{
    return {QStringLiteral("extension.js"), QStringLiteral("metadata.json"), QStringLiteral("install.json")};
}
QStringList integrationNames()
{
    return legacyIntegrationNames()+QStringList{QStringLiteral("taskbar.js"),QStringLiteral("stylesheet.css"),QStringLiteral("hologram.svg")};
}
QString loadManifest(const Options &options, Manifest *manifest)
{
    const QString path = manifestPath(options.prefix);
    QString error = checkPath(path, true);
    if (!error.isEmpty()) return error;
    QByteArray data;
    if (!readFile(path, &data)) return QStringLiteral("Cannot read installation manifest: %1").arg(path);
    QJsonParseError parseError;
    const QJsonObject object = QJsonDocument::fromJson(data, &parseError).object();
    const int schema = object.value(QStringLiteral("schemaVersion")).toInt();
    if (parseError.error != QJsonParseError::NoError || (schema != 1 && schema != 2 && schema != 3 && schema != 4 && schema != 5)
        || object.size() != (schema == 1 ? 6 : schema == 2 ? 8 : schema == 5 ? 10 : 9)
        || object.value(QStringLiteral("appId")).toString() != applicationId()
        || object.value(QStringLiteral("prefix")).toString() != options.prefix
        || object.value(QStringLiteral("dataHome")).toString() != options.dataHome
        || (schema >= 2 && object.value(QStringLiteral("configHome")).toString() != options.configHome))
        return QStringLiteral("Invalid manifest or installation paths do not match. Use the original --prefix, --data-home and --config-home.");
    const QJsonValue filesValue = object.value(QStringLiteral("files"));
    const QJsonArray files = filesValue.toArray();
    const QStringList allowed = schema == 1 ? legacyPayloads() : schema == 2 ? schemaTwoPayloads() : schema == 3 ? schemaThreePayloads() : schema == 4 ? schemaFourPayloads() : payloadPaths();
    if (!filesValue.isArray() || files.size() != allowed.size())
        return QStringLiteral("Manifest payload list is invalid.");
    QSet<QString> seen;
    for (const QJsonValue &value : files) {
        const QJsonObject entry = value.toObject();
        const QString relative = entry.value(QStringLiteral("path")).toString();
        Item item;
        if (!allowed.contains(relative) || seen.contains(relative)
            || !parseRecord(entry, relative, relative.startsWith(QStringLiteral("bin/")), &item))
            return QStringLiteral("Manifest contains an invalid or duplicate payload path.");
        seen.insert(relative);
        item.path = QDir(options.prefix).filePath(relative);
        manifest->items.append(item);
    }
    Item launcher;
    const QString launcherFile = schema == 1 ? legacyLauncherPath(options.dataHome) : launcherPath(options.configHome);
    if (!parseRecord(object.value(schema == 1 ? QStringLiteral("launcher") : QStringLiteral("autostart")).toObject(),
                     launcherFile, false, &launcher))
        return QStringLiteral("Manifest launcher path or permissions are invalid.");
    launcher.path = launcherFile;
    manifest->items.append(launcher);
    if (schema >= 5) {
        Item service;
        const QString path = servicePath(options.configHome);
        if (!parseRecord(object.value(QStringLiteral("service")).toObject(), path, false, &service))
            return QStringLiteral("Manifest session service path or permissions are invalid.");
        service.path = path;
        manifest->items.append(service);
    }
    if (schema >= 2) {
        const QJsonValue integration = object.value(QStringLiteral("gnomeIntegration"));
        const QJsonArray entries = integration.toArray();
        const auto allowedNames=schema<=3 ? legacyIntegrationNames() : integrationNames();
        if (!integration.isArray() || (!entries.isEmpty() && entries.size() != allowedNames.size()))
            return QStringLiteral("Manifest GNOME integration list is invalid.");
        QSet<QString> names;
        for (const QJsonValue &value : entries) {
            const QJsonObject entry = value.toObject();
            const QString expected = entry.value(QStringLiteral("path")).toString();
            const QString name = QFileInfo(expected).fileName();
            Item item;
            if (!allowedNames.contains(name) || names.contains(name)
                || expected != QDir(gnomeExtensionPath(options.dataHome)).filePath(name)
                || !parseRecord(entry, expected, false, &item))
                return QStringLiteral("Manifest GNOME integration path or permissions are invalid.");
            names.insert(name);
            item.path = expected;
            manifest->items.append(item);
        }
        manifest->gnome = !entries.isEmpty();
    }
    if (schema >= 3) {
        const QJsonValue integration = object.value(QStringLiteral("plasmaIntegration"));
        const QJsonArray entries = integration.toArray();
        QSet<QString> allowedPaths;
        for (const QString &relative : schemaThreePlasmaPayloads())
            allowedPaths.insert(QDir(options.dataHome).filePath(relative.mid(6))); // exact share/ payload mapping
        if (!integration.isArray() || entries.size() != allowedPaths.size())
            return QStringLiteral("Manifest Plasma integration list is invalid.");
        QSet<QString> seenPaths;
        for (const QJsonValue &value : entries) {
            const QJsonObject entry = value.toObject();
            const QString path = entry.value(QStringLiteral("path")).toString();
            Item item;
            if (!allowedPaths.contains(path) || seenPaths.contains(path) || !parseRecord(entry, path, false, &item))
                return QStringLiteral("Manifest Plasma integration path or permissions are invalid.");
            seenPaths.insert(path); item.path = path; manifest->items.append(item);
        }
    }
    manifest->schema = schema;
    return {};
}
QString verifyOwned(const QList<Item> &items, bool allowMissing)
{
    for (const Item &item : items) {
        const QString error = checkPath(item.path, true);
        if (!error.isEmpty()) return error;
        const QFileInfo info(item.path);
        if (!info.exists() && allowMissing) continue;
        QByteArray data;
        if (!readFile(item.path, &data) || digest(data) != item.hash
            || (info.permissions() & modeMask) != item.mode)
            return QStringLiteral("Preserved modified or unreadable owned file: %1").arg(item.path);
    }
    return {};
}
bool writeAtomic(const Item &item)
{
    QSaveFile file(item.path);
    file.setDirectWriteFallback(false);
    // Qt 6.4 commit() can miss buffered flush errors; check before publishing.
    return file.open(QIODevice::WriteOnly) && file.setPermissions(item.mode)
        && file.write(item.data) == item.data.size() && file.flush() && file.commit();
}
QStringList makeParents(const QString &filePath)
{
    QString current = QFileInfo(filePath).absolutePath();
    QStringList missing;
    while (!QFileInfo::exists(current) && current != QStringLiteral("/")) {
        missing.prepend(current);
        current = QFileInfo(current).absolutePath();
    }
    QStringList created;
    for (const QString &directory : missing) {
        if (!QDir().mkdir(directory)) break;
        created.append(directory);
    }
    return created;
}
void removeEmpty(QStringList directories)
{
    std::sort(directories.begin(), directories.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &directory : directories) QDir().rmdir(directory);
}
struct Operation {
    QStringList created;
    std::vector<std::unique_ptr<QLockFile>> locks;
    ~Operation() { unlock(); removeEmpty(created); }
    void unlock() { locks.clear(); }
    QString acquire(const QString &path, bool create)
    {
        const QString error = checkPath(path, true);
        if (!error.isEmpty()) return error;
        if (create) created.append(makeParents(path));
        else if (!QFileInfo(QFileInfo(path).absolutePath()).isDir()) return {};
        auto lock = std::make_unique<QLockFile>(path);
        lock->setStaleLockTime(0);
        if (!lock->tryLock(0))
            return QStringLiteral("Another installation operation is running, or the destination is not writable.");
        locks.push_back(std::move(lock));
        return {};
    }
};
QString acquireExternal(Operation &operation, const Options &paths, const Manifest &previous, bool gnome, bool create)
{
    QString error;
    if (previous.schema != 1 || create)
        error = operation.acquire(QDir(QFileInfo(launcherPath(paths.configHome)).absolutePath())
                                      .filePath(QStringLiteral(".desktop-monitor-autostart.lock")), create);
    if (error.isEmpty() && previous.schema == 1)
        error = operation.acquire(QDir(QFileInfo(legacyLauncherPath(paths.dataHome)).absolutePath())
                                      .filePath(QStringLiteral(".desktop-monitor-menu.lock")), false);
    if (error.isEmpty() && gnome)
        error = operation.acquire(QDir(QFileInfo(gnomeExtensionPath(paths.dataHome)).absolutePath())
                                      .filePath(QStringLiteral(".desktop-monitor-gnome.lock")), create);
    if (error.isEmpty() && (create || previous.schema >= 3))
        error = operation.acquire(QDir(paths.dataHome).filePath(QStringLiteral("plasma/.desktop-monitor-packages.lock")), create);
    return error;
}
QString apply(const QList<Action> &actions, Operation &operation)
{
    struct Undo { Item item; bool existed; };
    QList<Undo> undo;
    QString error;
    for (const Action &action : actions) {
        const Item &item = action.item;
        error = checkPath(item.path, true);
        if (error.isEmpty() && action.remove && !item.hash.isEmpty()) error = verifyOwned({item}, true);
        if (!error.isEmpty()) break;
        Item old{item.path, {}, {}, QFileInfo(item.path).permissions() & modeMask};
        const bool existed = QFileInfo::exists(item.path);
        if (existed && !readFile(item.path, &old.data)) {
            error = QStringLiteral("Cannot back up existing file: %1").arg(item.path);
            break;
        }
        if (action.remove) {
            if (!existed) continue;
            if (!QFile::remove(item.path)) {
                error = QStringLiteral("Cannot remove installation file: %1").arg(item.path);
                break;
            }
        } else {
            operation.created.append(makeParents(item.path));
            if (!writeAtomic(item)) {
                error = QStringLiteral("Cannot write installation file: %1").arg(item.path);
                break;
            }
        }
        undo.append({old, existed});
    }
    if (error.isEmpty()) return {};
    bool rolledBack = true;
    for (auto i = undo.crbegin(); i != undo.crend(); ++i)
        rolledBack = (i->existed ? writeAtomic(i->item) : QFile::remove(i->item.path)) && rolledBack;
    return error + (rolledBack ? QStringLiteral(" Changes were rolled back.")
                              : QStringLiteral(" Rollback was incomplete; inspect the installation before retrying."));
}
QStringList ownedDirectories(const QList<Item> &items, const Options &paths)
{
    QStringList directories;
    for (const Item &item : items) {
        QString parent = QFileInfo(item.path).absolutePath();
        while (parent.startsWith(paths.prefix + QLatin1Char('/'))) {
            directories.append(parent);
            parent = QFileInfo(parent).absolutePath();
        }
        if (QFileInfo(item.path).absolutePath() == gnomeExtensionPath(paths.dataHome))
            directories.append(gnomeExtensionPath(paths.dataHome));
        for (const QString &root : {plasmaThemePath(paths.dataHome), plasmaPanelTemplatePath(paths.dataHome)}) {
            QString parent = QFileInfo(item.path).absolutePath();
            while (parent == root || parent.startsWith(root + QLatin1Char('/'))) {
                directories.append(parent);
                parent = QFileInfo(parent).absolutePath();
            }
        }
    }
    directories.append(paths.prefix);
    return directories;
}
QString desktopString(QString text) { return text.replace(QStringLiteral("\\"), QStringLiteral("\\\\")); }
QString execArgument(QString text)
{
    text.replace(QStringLiteral("%"), QStringLiteral("%%"));
    text.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
    text.replace(QStringLiteral("\""), QStringLiteral("\\\""));
    text.replace(QStringLiteral("`"), QStringLiteral("\\`"));
    text.replace(QStringLiteral("$"), QStringLiteral("\\$"));
    return desktopString(QStringLiteral("\"") + text + QStringLiteral("\""));
}
} // namespace

QString applicationId() { return QStringLiteral("org.desktopmonitor.DesktopMonitorV2"); }
QString defaultPrefix(const QString &home) { return QDir(home).filePath(QStringLiteral(".local/lib/desktop-monitor-v2")); }
QString defaultDataHome(const QString &home, const QString &xdgDataHome)
{
    return !cleanPath(xdgDataHome).isEmpty() ? cleanPath(xdgDataHome) : QDir(home).filePath(QStringLiteral(".local/share"));
}
QString defaultConfigHome(const QString &home, const QString &xdgConfigHome)
{
    return !cleanPath(xdgConfigHome).isEmpty() ? cleanPath(xdgConfigHome) : QDir(home).filePath(QStringLiteral(".config"));
}
QString gnomeExtensionId() { return QStringLiteral("cyberdeck-v2@desktopmonitor.local"); }
QString plasmaThemeId() { return QStringLiteral("cyberdeck-v2-hologram"); }
QString plasmaPanelTemplateId() { return QStringLiteral("org.desktopmonitor.CyberdeckV2.Panel"); }
bool isGnomeDesktop(const QString &desktop)
{
    for (const QString &part : desktop.split(QLatin1Char(':'), Qt::SkipEmptyParts))
        if (part.compare(QStringLiteral("GNOME"), Qt::CaseInsensitive) == 0) return true;
    return false;
}
QStringList plasmaPayloadPaths()
{
    return schemaThreePlasmaPayloads();
}
QStringList payloadPaths()
{
    return schemaFourPayloads();
}
QStringList gnomePayloadPaths()
{
    QStringList files; const QString base=QStringLiteral("share/gnome-shell/extensions/")+gnomeExtensionId()+QLatin1Char('/');
    for (const auto &name : integrationNames()) if (name!=QStringLiteral("install.json")) files.append(base+name);
    return files;
}
QString manifestPath(const QString &prefix) { return QDir(prefix).filePath(manifestName); }
QString launcherPath(const QString &configHome)
{
    return QDir(configHome).filePath(QStringLiteral("autostart/org.desktopmonitor.CyberdeckV2.desktop"));
}
QString legacyLauncherPath(const QString &dataHome)
{
    return QDir(dataHome).filePath(QStringLiteral("applications/") + applicationId() + QStringLiteral(".desktop"));
}
QString gnomeExtensionPath(const QString &dataHome)
{
    return QDir(dataHome).filePath(QStringLiteral("gnome-shell/extensions/") + gnomeExtensionId());
}
QString plasmaThemePath(const QString &dataHome)
{
    return QDir(dataHome).filePath(QStringLiteral("plasma/desktoptheme/") + plasmaThemeId());
}
QString plasmaPanelTemplatePath(const QString &dataHome)
{
    return QDir(dataHome).filePath(QStringLiteral("plasma/layout-templates/") + plasmaPanelTemplateId());
}
QString desktopEntry(const QString &prefix)
{
    return QStringLiteral("[Desktop Entry]\nType=Application\nVersion=1.0\nName=Desktop Monitor v2 HUD\n"
                          "Comment=Desktop-attached Linux hardware and connection health\n"
                          "Exec=/usr/bin/env --chdir %1 -- ./desktop-monitor-manage session-start\n"
                          "NoDisplay=true\nTerminal=false\n")
        .arg(execArgument(QDir(prefix).filePath(QStringLiteral("bin"))));
}

QString serviceName() { return QStringLiteral("org.desktopmonitor.CyberdeckV2.service"); }
QString servicePath(const QString &configHome)
{
    return QDir(configHome).filePath(QStringLiteral("systemd/user/") + serviceName());
}
QString serviceUnit(const Options &options)
{
    auto quote = [](QString text, bool command = false) {
        text.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
        text.replace(QStringLiteral("\""), QStringLiteral("\\\""));
        text.replace(QStringLiteral("%"), QStringLiteral("%%"));
        if (command) text.replace(QStringLiteral("$"), QStringLiteral("$$"));
        return QStringLiteral("\"") + text + QStringLiteral("\"");
    };
    return QStringLiteral("[Unit]\nDescription=Cyberdeck v2 desktop renderer\n"
                          "PartOf=graphical-session.target\nAfter=graphical-session-pre.target\n"
                          "StartLimitIntervalSec=0\n\n[Service]\nType=exec\n"
                          "ExecStart=%1 --session\n"
                          "Environment=%2\nEnvironment=%3\n"
                          "Restart=always\nRestartSec=3\nTimeoutStopSec=8\n"
                          "StandardInput=null\nStandardOutput=journal\nStandardError=journal\n")
        .arg(quote(QDir(options.prefix).filePath(QStringLiteral("bin/desktop-monitor-v2")), true),
             quote(QStringLiteral("XDG_CONFIG_HOME=") + options.configHome),
             quote(QStringLiteral("XDG_DATA_HOME=") + options.dataHome));
}

Result install(const QString &stagedTree, const Options &options, const std::function<Result()> &beforeWrite)
{
    const Options paths = resolved(options);
    QString error = checkOptions(paths);
    const QString stage = boundPath(stagedTree);
    if (geteuid() == 0 && (options.prefix.isEmpty() || options.dataHome.isEmpty() || options.configHome.isEmpty()))
        return failure(QStringLiteral("Run without sudo. Root may only use explicit isolated --prefix, --data-home and --config-home paths."));
    if (error.isEmpty() && (stage.isEmpty() || stage == paths.prefix))
        error = QStringLiteral("Staged tree must be an absolute directory separate from the destination.");
    if (!error.isEmpty()) return failure(error);
    QList<Item> planned;
    for (const QString &relative : payloadPaths()) {
        const QString source = QDir(stage).filePath(relative);
        error = checkPath(source, true);
        Item item{QDir(paths.prefix).filePath(relative), {}, {}, normalMode(relative.startsWith(QStringLiteral("bin/")))};
        if (!error.isEmpty() || !readFile(source, &item.data) || item.data.isEmpty()
            || (relative.startsWith(QStringLiteral("bin/")) && !QFileInfo(source).isExecutable()))
            return failure(error.isEmpty() ? QStringLiteral("Missing, empty, or non-executable staged payload: %1").arg(source) : error);
        item.hash = digest(item.data);
        planned.append(item);
    }
    Operation operation;
    error = operation.acquire(QDir(paths.prefix).filePath(QStringLiteral(".desktop-monitor-install.lock")), true);
    if (!error.isEmpty()) return failure(error);
    Manifest previous;
    if (QFileInfo::exists(manifestPath(paths.prefix)) || QFileInfo(manifestPath(paths.prefix)).isSymbolicLink()) {
        error = loadManifest(paths, &previous);
        if (!error.isEmpty()) return failure(error);
    }
    const bool gnome = previous.gnome || isGnomeDesktop(qEnvironmentVariable("XDG_CURRENT_DESKTOP"));
    error = acquireExternal(operation, paths, previous, gnome, true);
    if (error.isEmpty()) error = verifyOwned(previous.items, false);
    if (!error.isEmpty()) return failure(error);
    Item autostart{launcherPath(paths.configHome), desktopEntry(paths.prefix).toUtf8(), {}, normalMode(false)};
    autostart.hash = digest(autostart.data);
    planned.append(autostart);
    Item service{servicePath(paths.configHome), serviceUnit(paths).toUtf8(), {}, normalMode(false)};
    service.hash = digest(service.data);
    planned.append(service);
    QList<Item> integration;
    if (gnome) {
        const QString portable = QDir(paths.prefix).filePath(QStringLiteral("share/gnome-shell/extensions/") + gnomeExtensionId());
        for (const QString &name : integrationNames()) {
            QByteArray data;
            if (name == QStringLiteral("install.json"))
                data = QJsonDocument(QJsonObject{{QStringLiteral("executable"), QDir(paths.prefix).filePath(QStringLiteral("bin/desktop-monitor-v2"))}}).toJson();
            else {
                const QString portablePath = QDir(portable).filePath(name);
                for (const Item &item : planned) if (item.path == portablePath) { data = item.data; break; }
            }
            Item item{QDir(gnomeExtensionPath(paths.dataHome)).filePath(name), data, digest(data), normalMode(false)};
            integration.append(item);
            planned.append(item);
        }
    }
    QList<Item> plasmaIntegration;
    for (const QString &relative : plasmaPayloadPaths()) {
        const QString portablePath = QDir(paths.prefix).filePath(relative);
        QByteArray data;
        for (const Item &item : planned) if (item.path == portablePath) { data = item.data; break; }
        Item item{QDir(paths.dataHome).filePath(relative.mid(6)), data, digest(data), normalMode(false)};
        plasmaIntegration.append(item); planned.append(item);
    }
    QSet<QString> previousPaths;
    for (const Item &item : previous.items) previousPaths.insert(item.path);
    QSet<QString> plannedPaths;
    for (const Item &item : planned) {
        if (plannedPaths.contains(item.path) || item.path == manifestPath(paths.prefix))
            return failure(QStringLiteral("Installation destinations overlap."));
        plannedPaths.insert(item.path);
        error = checkPath(item.path, true);
        if (error.isEmpty() && !previousPaths.contains(item.path) && QFileInfo::exists(item.path))
            error = QStringLiteral("Refusing to overwrite an unowned file: %1").arg(item.path);
        if (!error.isEmpty()) return failure(error);
    }
    QJsonArray files;
    for (int i = 0; i < payloadPaths().size(); ++i) files.append(record(planned.at(i), payloadPaths().at(i)));
    QJsonArray gnomeRecords;
    for (const Item &item : integration) gnomeRecords.append(record(item, item.path));
    QJsonArray plasmaRecords;
    for (const Item &item : plasmaIntegration) plasmaRecords.append(record(item, item.path));
    const QJsonObject manifest{{QStringLiteral("schemaVersion"), 5}, {QStringLiteral("appId"), applicationId()},
        {QStringLiteral("prefix"), paths.prefix}, {QStringLiteral("dataHome"), paths.dataHome},
        {QStringLiteral("configHome"), paths.configHome}, {QStringLiteral("files"), files},
        {QStringLiteral("autostart"), record(autostart, autostart.path)},
        {QStringLiteral("service"), record(service, service.path)}, {QStringLiteral("gnomeIntegration"), gnomeRecords},
        {QStringLiteral("plasmaIntegration"), plasmaRecords}};
    QList<Action> actions;
    for (const Item &item : planned) actions.append({item, false});
    for (const Item &item : previous.items) if (!plannedPaths.contains(item.path)) actions.append({item, true});
    // Publish ownership only after payload writes and legacy removals succeed.
    actions.append({{manifestPath(paths.prefix), QJsonDocument(manifest).toJson(), {}, normalMode(false)}, false});
    if (beforeWrite) {
        const auto ready = beforeWrite();
        if (!ready.ok) return ready;
    }
    error = apply(actions, operation);
    if (!error.isEmpty()) return failure(error);
    operation.unlock();
    removeEmpty(ownedDirectories(previous.items, paths));
    QString message = QStringLiteral("Installed desktop-attached v2 HUD in %1\nSession autostart: %2\nOwned session supervision installed. No application-menu launcher or system-wide service was installed.")
                          .arg(paths.prefix, autostart.path);
    if (gnome) message += QStringLiteral("\nGNOME bridge and taskbar files installed. No extension settings were changed by file installation. The native activation helper enables the owned bridge when supported; newly discovered or updated code may require logout/login without restarting GNOME Shell.");
    message += QStringLiteral("\nOptional Plasma taskbar style and panel template installed for this user. No appearance or panel settings were changed; no panel was created. Other desktops keep their existing taskbar.");
    return {true, message};
}

Result uninstall(const Options &options)
{
    const Options paths = resolved(options);
    QString error = checkOptions(paths);
    if (!error.isEmpty()) return failure(error);
    const QString activation = QDir(paths.prefix).filePath(QStringLiteral(".desktop-monitor-plasma-activation.json"));
    if (QFileInfo::exists(activation) || QFileInfo(activation).isSymbolicLink())
        return failure(QStringLiteral("Plasma activation is active or unresolved. Run desktop-monitor-manage revert-plasma before uninstalling; the activation receipt and helper were preserved."));
    const QString gnomeActivation=QDir(paths.prefix).filePath(QStringLiteral(".desktop-monitor-gnome-activation.json"));
    if (QFileInfo::exists(gnomeActivation) || QFileInfo(gnomeActivation).isSymbolicLink())
        return failure(QStringLiteral("GNOME activation is active or pending. Run desktop-monitor-manage revert-gnome before uninstalling; the activation receipt and helper were preserved."));
    if (!QFileInfo(paths.prefix).isDir()) return failure(QStringLiteral("No installation found at %1").arg(paths.prefix));
    Operation operation;
    error = operation.acquire(QDir(paths.prefix).filePath(QStringLiteral(".desktop-monitor-install.lock")), false);
    if (!error.isEmpty()) return failure(error);
    Manifest previous;
    error = loadManifest(paths, &previous);
    if (error.isEmpty()) error = acquireExternal(operation, paths, previous, previous.gnome, false);
    if (error.isEmpty()) error = verifyOwned(previous.items, true);
    if (!error.isEmpty()) return failure(error + QStringLiteral(" No installed files were removed."));
    QList<Action> actions;
    for (const Item &item : previous.items) actions.append({item, true});
    actions.append({{manifestPath(paths.prefix), {}, {}, normalMode(false)}, true});
    error = apply(actions, operation);
    if (!error.isEmpty()) return failure(error);
    operation.unlock();
    removeEmpty(ownedDirectories(previous.items, paths));
    return {true, QStringLiteral("Uninstalled v2 HUD and owned session integration, Plasma style and panel template files. Unrelated files, user settings and version 1 were preserved. No extension enable/disable, appearance or panel settings were changed.")};
}
Result verifyRuntimeInstallation(const Options &options, Options *resolvedOptions, bool *ownedService)
{
    const Options paths = resolved(options);
    QString error = checkOptions(paths);
    Manifest manifest;
    if (error.isEmpty()) error = loadManifest(paths, &manifest);
    if (error.isEmpty()) error = verifyOwned(manifest.items, false);
    if (!error.isEmpty()) return failure(error);
    if (ownedService) *ownedService = manifest.schema >= 5;
    if (resolvedOptions) *resolvedOptions = paths;
    return {true, QStringLiteral("Verified owned runtime installation.")};
}
Result verifyInstallation(const Options &options, Options *resolvedOptions)
{
    const Options paths = resolved(options);
    QString error = checkOptions(paths);
    Manifest manifest;
    if (error.isEmpty()) error = loadManifest(paths, &manifest);
    if (error.isEmpty() && manifest.schema != 3 && manifest.schema != 4 && manifest.schema != 5)
        error = QStringLiteral("Update the per-user v2 installation before activating Plasma integration.");
    if (error.isEmpty()) error = verifyOwned(manifest.items, false);
    if (!error.isEmpty()) return failure(error);
    if (resolvedOptions) *resolvedOptions = paths;
    return {true, QStringLiteral("Verified installed v2 files and per-user integration.")};
}
Result resolveOptions(const Options &options, Options *resolvedOptions)
{
    const Options paths = resolved(options);
    const QString error = checkOptions(paths);
    if (!error.isEmpty()) return failure(error);
    if (resolvedOptions) *resolvedOptions = paths;
    return {true, {}};
}
Result verifyGnomeInstallation(const Options &options, Options *resolvedOptions)
{
    const Options paths=resolved(options); QString error=checkOptions(paths); Manifest manifest;
    if (error.isEmpty()) error=loadManifest(paths,&manifest);
    if (error.isEmpty() && ((manifest.schema!=4 && manifest.schema!=5) || !manifest.gnome))
        error=QStringLiteral("Install the current GNOME bridge/taskbar integration from its GNOME session before activation.");
    if (error.isEmpty()) error=verifyOwned(manifest.items,false);
    if (!error.isEmpty()) return failure(error);
    if (resolvedOptions) *resolvedOptions=paths;
    return {true,QStringLiteral("Verified the installed GNOME integration.")};
}
} // namespace InstallManager
