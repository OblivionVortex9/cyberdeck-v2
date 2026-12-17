#include "InstallManager.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>
#include <QTextStream>

#include <memory>

#include <csignal>
#include <sys/resource.h>
#include <unistd.h>

namespace {
const QStringList schemaTwoPayloads{
    QStringLiteral("bin/desktop-monitor-v2"),
    QStringLiteral("bin/desktop-monitor-storage-probe"),
    QStringLiteral("bin/desktop-monitor-sensor-probe"),
    QStringLiteral("bin/desktop-monitor-gpu-probe"),
    QStringLiteral("bin/desktop-monitor-workspace-probe"),
    QStringLiteral("bin/desktop-monitor-manage"),
    QStringLiteral("share/gnome-shell/extensions/cyberdeck-v2@desktopmonitor.local/extension.js"),
    QStringLiteral("share/gnome-shell/extensions/cyberdeck-v2@desktopmonitor.local/metadata.json")
};
const QStringList expectedPlasmaPayloads{
    QStringLiteral("share/plasma/desktoptheme/cyberdeck-v2-hologram/metadata.json"),
    QStringLiteral("share/plasma/desktoptheme/cyberdeck-v2-hologram/colors"),
    QStringLiteral("share/plasma/desktoptheme/cyberdeck-v2-hologram/plasmarc"),
    QStringLiteral("share/plasma/desktoptheme/cyberdeck-v2-hologram/NOTICE.txt"),
    QStringLiteral("share/plasma/desktoptheme/cyberdeck-v2-hologram/LICENSE.txt"),
    QStringLiteral("share/plasma/desktoptheme/cyberdeck-v2-hologram/widgets/panel-background.svg"),
    QStringLiteral("share/plasma/desktoptheme/cyberdeck-v2-hologram/widgets/tasks.svg"),
    QStringLiteral("share/plasma/desktoptheme/cyberdeck-v2-hologram/solid/widgets/panel-background.svg"),
    QStringLiteral("share/plasma/desktoptheme/cyberdeck-v2-hologram/opaque/widgets/panel-background.svg"),
    QStringLiteral("share/plasma/layout-templates/org.desktopmonitor.CyberdeckV2.Panel/metadata.json"),
    QStringLiteral("share/plasma/layout-templates/org.desktopmonitor.CyberdeckV2.Panel/NOTICE.txt"),
    QStringLiteral("share/plasma/layout-templates/org.desktopmonitor.CyberdeckV2.Panel/LICENSE.txt"),
    QStringLiteral("share/plasma/layout-templates/org.desktopmonitor.CyberdeckV2.Panel/contents/layout.js")
};
const QStringList schemaThreePayloads = schemaTwoPayloads + expectedPlasmaPayloads;
const QStringList newGnomePayloads{
    QStringLiteral("share/gnome-shell/extensions/cyberdeck-v2@desktopmonitor.local/taskbar.js"),
    QStringLiteral("share/gnome-shell/extensions/cyberdeck-v2@desktopmonitor.local/stylesheet.css"),
    QStringLiteral("share/gnome-shell/extensions/cyberdeck-v2@desktopmonitor.local/hologram.svg")
};
const QStringList expectedPayloads = schemaThreePayloads + newGnomePayloads;

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool writeFile(const QString &path, const QByteArray &contents)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.commit();
}

QByteArray sha256(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash digest(QCryptographicHash::Sha256);
    return digest.addData(&file) ? digest.result().toHex() : QByteArray();
}

bool copyTree(const QString &source, const QString &destination)
{
    if (!QDir().mkpath(destination)) return false;
    const QDir directory(source);
    for (const auto &entry : directory.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden)) {
        const QString target = QDir(destination).filePath(entry.fileName());
        if (entry.isSymLink()) return false;
        if (entry.isDir()) {
            if (!copyTree(entry.absoluteFilePath(), target)) return false;
        } else if (!QFile::copy(entry.absoluteFilePath(), target)
                   || !QFile::setPermissions(target, entry.permissions())) return false;
    }
    return true;
}

struct ProcessResult {
    bool started = false;
    bool finished = false;
    int code = -1;
    QProcess::ExitStatus status = QProcess::CrashExit;
    QByteArray output;
};

ProcessResult run(const QString &program, const QStringList &arguments,
                  const QProcessEnvironment &environment = QProcessEnvironment::systemEnvironment(),
                  int timeoutMs = 15000, qint64 fileSizeLimit = -1)
{
    QProcess process;
    if (fileSizeLimit >= 0) {
        process.setChildProcessModifier([fileSizeLimit] {
            // Fail a real staged write without disk exhaustion, permissions
            // assumptions, or an installer-only testing hook.
            std::signal(SIGXFSZ, SIG_IGN);
            const rlimit limit{rlim_t(fileSizeLimit), rlim_t(fileSizeLimit)};
            if (setrlimit(RLIMIT_FSIZE, &limit) != 0) _exit(93);
        });
    }
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(program, arguments);
    ProcessResult result;
    result.started = process.waitForStarted(3000);
    result.finished = result.started && process.waitForFinished(timeoutMs);
    if (!result.finished && process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(3000);
    }
    result.code = process.exitCode();
    result.status = process.exitStatus();
    result.output = process.readAll();
    return result;
}

QProcessEnvironment isolatedEnvironment(const QString &root, const QString &dataHome)
{
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("XDG_DATA_HOME"), dataHome);
    environment.insert(QStringLiteral("XDG_CURRENT_DESKTOP"), QStringLiteral("KDE"));
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"), QDir(root).filePath(QStringLiteral("config")));
    environment.insert(QStringLiteral("XDG_CACHE_HOME"), QDir(root).filePath(QStringLiteral("cache")));
    environment.insert(QStringLiteral("XDG_STATE_HOME"), QDir(root).filePath(QStringLiteral("state")));
    const QString runtime = QDir(root).filePath(QStringLiteral("runtime"));
    QDir().mkpath(runtime);
    QFile::setPermissions(runtime, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), runtime);
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    environment.insert(QStringLiteral("QT_QUICK_BACKEND"), QStringLiteral("software"));
    environment.insert(QStringLiteral("QSG_RENDER_LOOP"), QStringLiteral("basic"));
    environment.insert(QStringLiteral("QML_DISABLE_DISK_CACHE"), QStringLiteral("1"));
    environment.insert(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"), QStringLiteral("unix:path=") + QDir(runtime).filePath(QStringLiteral("no-session-bus")));
    environment.remove(QStringLiteral("DISPLAY"));
    environment.remove(QStringLiteral("WAYLAND_DISPLAY"));
    return environment;
}

class CaseDirectory final {
public:
    CaseDirectory()
        : root(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("install-case-XXXXXX")))
    {
        options.prefix = QDir(root.path()).filePath(QStringLiteral("application"));
        options.dataHome = QDir(root.path()).filePath(QStringLiteral("user-data"));
        options.configHome = QDir(root.path()).filePath(QStringLiteral("config"));
    }
    QString path(const QString &relative) const { return QDir(options.prefix).filePath(relative); }
    QTemporaryDir root;
    InstallManager::Options options;
};
class ScopedDesktop final {
public:
    explicit ScopedDesktop(const QByteArray &desktop)
        : present(qEnvironmentVariableIsSet("XDG_CURRENT_DESKTOP")), before(qgetenv("XDG_CURRENT_DESKTOP"))
    { qputenv("XDG_CURRENT_DESKTOP", desktop); }
    ~ScopedDesktop()
    { if (present) qputenv("XDG_CURRENT_DESKTOP", before); else qunsetenv("XDG_CURRENT_DESKTOP"); }
private:
    bool present;
    QByteArray before;
};
}

class InstallTest final : public QObject
{
    Q_OBJECT
private:
    std::unique_ptr<QTemporaryDir> m_stageRoot;
    QString m_stage;
    QString m_manager;
    QString m_gio;
    std::unique_ptr<ScopedDesktop> m_desktop;

    QStringList legacyPayloads() const
    {
        auto paths = expectedPayloads.mid(0, 6);
        paths.append(QStringLiteral("share/icons/hicolor/scalable/apps/org.desktopmonitor.DesktopMonitorV2.svg"));
        return paths;
    }
    QFile::Permissions ownedMode(bool executable) const
    {
        auto mode = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther;
        if (executable) mode |= QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther;
        return mode;
    }
    bool makeLegacy(const CaseDirectory &area, bool tiny = false)
    {
        QJsonArray files;
        for (const QString &relative : legacyPayloads()) {
            const bool executable = relative.startsWith(QStringLiteral("bin/"));
            const QByteArray data = executable ? (tiny ? QByteArray("#!/bin/sh\nexit 0\n") : readFile(QDir(m_stage).filePath(relative)))
                                               : QByteArray("<svg xmlns=\"http://www.w3.org/2000/svg\"/>\n");
            const QString path = area.path(relative);
            if (data.isEmpty() || !writeFile(path, data) || !QFile::setPermissions(path, ownedMode(executable))) return false;
            files.append(QJsonObject{{QStringLiteral("path"), relative},
                {QStringLiteral("sha256"), QString::fromLatin1(sha256(path))},
                {QStringLiteral("permissions"), int(ownedMode(executable))}});
        }
        const QString launcher = InstallManager::legacyLauncherPath(area.options.dataHome);
        if (!writeFile(launcher, "[Desktop Entry]\nType=Application\nName=Desktop Monitor v2\nExec=legacy-windowed-fixture\n")
            || !QFile::setPermissions(launcher, ownedMode(false))) return false;
        const QJsonObject manifest{{QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("appId"), InstallManager::applicationId()},
            {QStringLiteral("prefix"), area.options.prefix}, {QStringLiteral("dataHome"), area.options.dataHome},
            {QStringLiteral("files"), files}, {QStringLiteral("launcher"), QJsonObject{
                {QStringLiteral("path"), launcher}, {QStringLiteral("sha256"), QString::fromLatin1(sha256(launcher))},
                {QStringLiteral("permissions"), int(ownedMode(false))}}}};
        return writeFile(InstallManager::manifestPath(area.options.prefix), QJsonDocument(manifest).toJson());
    }

    bool makeSchemaTwo(const CaseDirectory &area, bool gnome = false, bool tiny = false)
    {
        QJsonArray files;
        for (const QString &relative : schemaTwoPayloads) {
            const bool executable = relative.startsWith(QStringLiteral("bin/"));
            const QByteArray data = tiny ? QByteArray("schema two fixture\n") : readFile(QDir(m_stage).filePath(relative));
            const QString path = area.path(relative);
            if (data.isEmpty() || !writeFile(path, data) || !QFile::setPermissions(path, ownedMode(executable))) return false;
            files.append(QJsonObject{{QStringLiteral("path"), relative},
                {QStringLiteral("sha256"), QString::fromLatin1(sha256(path))},
                {QStringLiteral("permissions"), int(ownedMode(executable))}});
        }
        const QString autostart = InstallManager::launcherPath(area.options.configHome);
        if (!writeFile(autostart, InstallManager::desktopEntry(area.options.prefix).replace(QStringLiteral("./desktop-monitor-manage session-start"), QStringLiteral("./desktop-monitor-v2 --session")).toUtf8())
            || !QFile::setPermissions(autostart, ownedMode(false))) return false;
        QJsonArray integration;
        if (gnome) {
            for (const QString &name : {QStringLiteral("extension.js"), QStringLiteral("metadata.json"), QStringLiteral("install.json")}) {
                const QString path = QDir(InstallManager::gnomeExtensionPath(area.options.dataHome)).filePath(name);
                const QByteArray data = name == QStringLiteral("install.json")
                    ? QJsonDocument(QJsonObject{{QStringLiteral("executable"), area.path(QStringLiteral("bin/desktop-monitor-v2"))}}).toJson()
                    : readFile(area.path(QStringLiteral("share/gnome-shell/extensions/") + InstallManager::gnomeExtensionId() + QLatin1Char('/') + name));
                if (data.isEmpty() || !writeFile(path, data) || !QFile::setPermissions(path, ownedMode(false))) return false;
                integration.append(QJsonObject{{QStringLiteral("path"), path},
                    {QStringLiteral("sha256"), QString::fromLatin1(sha256(path))},
                    {QStringLiteral("permissions"), int(ownedMode(false))}});
            }
        }
        const QJsonObject manifest{{QStringLiteral("schemaVersion"), 2}, {QStringLiteral("appId"), InstallManager::applicationId()},
            {QStringLiteral("prefix"), area.options.prefix}, {QStringLiteral("dataHome"), area.options.dataHome},
            {QStringLiteral("configHome"), area.options.configHome}, {QStringLiteral("files"), files},
            {QStringLiteral("autostart"), QJsonObject{{QStringLiteral("path"), autostart},
                {QStringLiteral("sha256"), QString::fromLatin1(sha256(autostart))}, {QStringLiteral("permissions"), int(ownedMode(false))}}},
            {QStringLiteral("gnomeIntegration"), integration}};
        return writeFile(InstallManager::manifestPath(area.options.prefix), QJsonDocument(manifest).toJson());
    }
    bool makeSchemaThree(const CaseDirectory &area, bool gnome = false, bool tiny = false)
    {
        if (!makeSchemaTwo(area,gnome,tiny)) return false;
        const QString path=InstallManager::manifestPath(area.options.prefix);
        auto manifest=QJsonDocument::fromJson(readFile(path)).object();
        auto files=manifest.value(QStringLiteral("files")).toArray(); QJsonArray plasma;
        for (const auto &relative : expectedPlasmaPayloads) {
            const auto bytes=tiny ? QByteArray("schema three fixture\n") : readFile(QDir(m_stage).filePath(relative));
            const QString portable=area.path(relative), external=QDir(area.options.dataHome).filePath(relative.mid(6));
            for (const auto &destination : {portable,external})
                if (bytes.isEmpty() || !writeFile(destination,bytes) || !QFile::setPermissions(destination,ownedMode(false))) return false;
            files.append(QJsonObject{{QStringLiteral("path"),relative},{QStringLiteral("sha256"),QString::fromLatin1(sha256(portable))},{QStringLiteral("permissions"),int(ownedMode(false))}});
            plasma.append(QJsonObject{{QStringLiteral("path"),external},{QStringLiteral("sha256"),QString::fromLatin1(sha256(external))},{QStringLiteral("permissions"),int(ownedMode(false))}});
        }
        manifest.insert(QStringLiteral("schemaVersion"),3); manifest.insert(QStringLiteral("files"),files); manifest.insert(QStringLiteral("plasmaIntegration"),plasma);
        return writeFile(path,QJsonDocument(manifest).toJson());
    }

    bool makeSchemaFour(const CaseDirectory &area)
    {
        if (!makeSchemaThree(area)) return false;
        const QString path=InstallManager::manifestPath(area.options.prefix);
        auto manifest=QJsonDocument::fromJson(readFile(path)).object();
        auto files=manifest.value(QStringLiteral("files")).toArray();
        for (const auto &relative : newGnomePayloads) {
            const QString destination=area.path(relative);
            const QByteArray bytes=readFile(QDir(m_stage).filePath(relative));
            if (bytes.isEmpty() || !writeFile(destination,bytes)
                || !QFile::setPermissions(destination,ownedMode(false))) return false;
            files.append(QJsonObject{{QStringLiteral("path"),relative},
                {QStringLiteral("sha256"),QString::fromLatin1(sha256(destination))},
                {QStringLiteral("permissions"),int(ownedMode(false))}});
        }
        manifest.insert(QStringLiteral("schemaVersion"),4);
        manifest.insert(QStringLiteral("files"),files);
        return writeFile(path,QJsonDocument(manifest).toJson());
    }

    void verifyInstalled(const InstallManager::Options &options, const QString &source)
    {
        for (const auto &relative : expectedPayloads) {
            const QString path = QDir(options.prefix).filePath(relative);
            QVERIFY2(QFileInfo(path).isFile() && !QFileInfo(path).isSymLink(), qPrintable(relative));
            QCOMPARE(sha256(path), sha256(QDir(source).filePath(relative)));
            if (relative.startsWith(QStringLiteral("bin/"))) QVERIFY(QFileInfo(path).isExecutable());
        }
        QVERIFY(QFileInfo(InstallManager::manifestPath(options.prefix)).isFile());
        QVERIFY(QFileInfo(InstallManager::launcherPath(options.configHome)).isFile());
        QVERIFY(QFileInfo(InstallManager::servicePath(options.configHome)).isFile());
        QCOMPARE(readFile(InstallManager::servicePath(options.configHome)), InstallManager::serviceUnit(options).toUtf8());
        for (const QString &relative : expectedPlasmaPayloads) {
            const QString path = QDir(options.dataHome).filePath(relative.mid(6));
            QVERIFY2(QFileInfo(path).isFile() && !QFileInfo(path).isSymLink(), qPrintable(path));
            QCOMPARE(sha256(path), sha256(QDir(source).filePath(relative)));
            const auto mask = ownedMode(true) | QFile::WriteGroup | QFile::WriteOther;
            QCOMPARE(QFile::permissions(path) & mask, ownedMode(false));
        }
        if (QFileInfo::exists(QDir(InstallManager::gnomeExtensionPath(options.dataHome)).filePath(QStringLiteral("metadata.json"))))
            for (const auto &relative : InstallManager::gnomePayloadPaths())
                QCOMPARE(sha256(QDir(options.dataHome).filePath(relative.mid(6))),sha256(QDir(source).filePath(relative)));
    }

private slots:
    void initTestCase()
    {
        m_desktop = std::make_unique<ScopedDesktop>(QByteArray("KDE"));
        m_gio = QStandardPaths::findExecutable(QStringLiteral("gio"));
        QVERIFY2(!m_gio.isEmpty(), "Verification requires gio (Debian/Ubuntu package libglib2.0-bin); missing validation tools are not a pass.");
        const QString build = QCoreApplication::applicationDirPath();
        m_manager = QDir(build).filePath(QStringLiteral("desktop-monitor-manage"));
        QVERIFY2(QFileInfo(m_manager).isExecutable(), "Build the actual install manager before running installation tests.");
        m_stageRoot = std::make_unique<QTemporaryDir>(QDir(build).filePath(QStringLiteral("install-stage-XXXXXX")));
        QVERIFY(m_stageRoot->isValid());
        m_stage = QDir(m_stageRoot->path()).filePath(QStringLiteral("staged-tree"));
        auto stagingEnvironment = QProcessEnvironment::systemEnvironment();
        stagingEnvironment.remove(QStringLiteral("DESTDIR"));
        stagingEnvironment.remove(QStringLiteral("CMAKE_INSTALL_MODE"));
        const auto result = run(QStringLiteral("cmake"), {QStringLiteral("--install"), build,
            QStringLiteral("--prefix"), m_stage, QStringLiteral("--component"), QStringLiteral("Runtime")}, stagingEnvironment);
        QVERIFY2(result.started && result.finished && result.status == QProcess::NormalExit && result.code == 0,
                 result.output.constData());
        for (const auto &relative : expectedPayloads)
            QVERIFY2(QFileInfo(QDir(m_stage).filePath(relative)).isFile(), qPrintable(relative));
        auto actual = InstallManager::payloadPaths(); actual.sort();
        auto expected = expectedPayloads; expected.sort();
        QCOMPARE(actual, expected);
    }

    void cleanupTestCase() { m_desktop.reset(); }

    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }

    void defaultsUseTheSuppliedAccountAndAbsoluteXdgPaths()
    {
        const QString home = QStringLiteral("/test-fixture/accounts/Unicode Ω user");
        QCOMPARE(InstallManager::defaultPrefix(home), home + QStringLiteral("/.local/lib/desktop-monitor-v2"));
        QCOMPARE(InstallManager::defaultDataHome(home, {}), home + QStringLiteral("/.local/share"));
        QCOMPARE(InstallManager::defaultDataHome(home, QStringLiteral("relative-data")), home + QStringLiteral("/.local/share"));
        QCOMPARE(InstallManager::defaultDataHome(home, QStringLiteral("/test-fixture/custom data")), QStringLiteral("/test-fixture/custom data"));
        QCOMPARE(InstallManager::defaultConfigHome(home, {}), home + QStringLiteral("/.config"));
        QCOMPARE(InstallManager::defaultConfigHome(home, QStringLiteral("relative-config")), home + QStringLiteral("/.config"));
        QCOMPARE(InstallManager::defaultConfigHome(home, QStringLiteral("/test-fixture/config Ω")), QStringLiteral("/test-fixture/config Ω"));
        QVERIFY(InstallManager::isGnomeDesktop(QStringLiteral("ubuntu:GNOME")));
        QVERIFY(InstallManager::isGnomeDesktop(QStringLiteral("GNOME:GNOME-Classic")));
        QVERIFY(!InstallManager::isGnomeDesktop(QStringLiteral("KDE")));
        QVERIFY(!InstallManager::isGnomeDesktop(QStringLiteral("GNOMEISH")));
        QCOMPARE(InstallManager::applicationId(), QStringLiteral("org.desktopmonitor.DesktopMonitorV2"));
    }

    void schemaFourUpgradeAddsTrackedSupervisionAndReplacesOnlyOwnedAutostart()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(makeSchemaFour(area));
        QVERIFY(!QFileInfo::exists(InstallManager::servicePath(area.options.configHome)));
        QVERIFY(readFile(InstallManager::launcherPath(area.options.configHome)).contains("./desktop-monitor-v2 --session"));
        bool paused=false; int observedSchema=-1;
        const auto upgraded=InstallManager::install(m_stage,area.options,[&] {
            paused=true;
            observedSchema=QJsonDocument::fromJson(readFile(InstallManager::manifestPath(area.options.prefix))).object()
                               .value(QStringLiteral("schemaVersion")).toInt();
            return InstallManager::Result{true,{}};
        });
        QVERIFY2(upgraded.ok,qPrintable(upgraded.message)); QVERIFY(paused); QCOMPARE(observedSchema,4);
        const auto manifest=QJsonDocument::fromJson(readFile(InstallManager::manifestPath(area.options.prefix))).object();
        QCOMPARE(manifest.value(QStringLiteral("schemaVersion")).toInt(),5);
        const auto service=manifest.value(QStringLiteral("service")).toObject();
        QCOMPARE(service.value(QStringLiteral("path")).toString(),InstallManager::servicePath(area.options.configHome));
        QCOMPARE(service.value(QStringLiteral("sha256")).toString().toLatin1(),sha256(InstallManager::servicePath(area.options.configHome)));
        QVERIFY(readFile(InstallManager::launcherPath(area.options.configHome)).contains("./desktop-monitor-manage session-start"));
        InstallManager::Options verified; bool owned=false;
        QVERIFY(InstallManager::verifyRuntimeInstallation(area.options,&verified,&owned).ok); QVERIFY(owned);
        QVERIFY(InstallManager::uninstall(area.options).ok);
        QVERIFY(!QFileInfo::exists(InstallManager::servicePath(area.options.configHome)));
    }

    void foreignOrModifiedServiceRefusesBeforeRuntimePause()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        const QString service=InstallManager::servicePath(area.options.configHome);
        QVERIFY(writeFile(service,"foreign service\n"));
        bool paused=false;
        auto result=InstallManager::install(m_stage,area.options,[&] {paused=true;return InstallManager::Result{true,{}};});
        QVERIFY(!result.ok); QVERIFY(!paused); QCOMPARE(readFile(service),QByteArray("foreign service\n"));
        QVERIFY(QFile::remove(service)); QVERIFY(InstallManager::install(m_stage,area.options).ok);
        const auto owned=readFile(service); QVERIFY(writeFile(service,"modified owned service\n"));
        result=InstallManager::install(m_stage,area.options,[&] {paused=true;return InstallManager::Result{true,{}};});
        QVERIFY(!result.ok); QVERIFY(!paused);
        QVERIFY(!InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(service),QByteArray("modified owned service\n"));
        QVERIFY(writeFile(service,owned)); QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void refusedRuntimePauseDoesNotPublishOrReplaceFiles()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage,area.options).ok);
        const auto manifest=readFile(InstallManager::manifestPath(area.options.prefix));
        const auto renderer=sha256(area.path(QStringLiteral("bin/desktop-monitor-v2")));
        int calls=0;
        const auto result=InstallManager::install(m_stage,area.options,[&] {
            ++calls; return InstallManager::Result{false,QStringLiteral("Owned runtime could not be paused")};
        });
        QVERIFY(!result.ok); QCOMPARE(calls,1);
        QCOMPARE(readFile(InstallManager::manifestPath(area.options.prefix)),manifest);
        QCOMPARE(sha256(area.path(QStringLiteral("bin/desktop-monitor-v2"))),renderer);
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void sessionUnitKeepsPortableNativePathsAndRestartsCleanAndCrashExits()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        area.options.prefix=QDir(area.root.path()).filePath(QStringLiteral("prefix space% dollar$"));
        area.options.configHome=QDir(area.root.path()).filePath(QStringLiteral("config% dollar$"));
        const auto result=InstallManager::install(m_stage,area.options);
        QVERIFY2(result.ok,qPrintable(result.message));
        const auto unit=readFile(InstallManager::servicePath(area.options.configHome));
        QVERIFY(unit.contains("Restart=always\n")); QVERIFY(unit.contains("RestartSec=3\n"));
        QVERIFY(unit.contains("StartLimitIntervalSec=0\n"));
        QVERIFY(unit.contains("PartOf=graphical-session.target\n"));
        QVERIFY(unit.contains("After=graphical-session-pre.target\n"));
        QVERIFY(unit.contains("StandardInput=null\n"));
        QVERIFY(unit.contains("prefix space%% dollar$$"));
        QVERIFY(unit.contains("Environment=\"XDG_CONFIG_HOME="));
        QVERIFY(!unit.contains("WantedBy=")); QVERIFY(!unit.contains("User="));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void installedFilesManifestAndAutostartMatchActualBuild()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        const auto result = InstallManager::install(m_stage, area.options);
        QVERIFY2(result.ok, qPrintable(result.message));
        verifyInstalled(area.options, m_stage);
        const auto manifest = QJsonDocument::fromJson(readFile(InstallManager::manifestPath(area.options.prefix))).object();
        QCOMPARE(manifest.value(QStringLiteral("schemaVersion")).toInt(), 5);
        QCOMPARE(manifest.value(QStringLiteral("appId")).toString(), InstallManager::applicationId());
        QCOMPARE(manifest.value(QStringLiteral("prefix")).toString(), area.options.prefix);
        QCOMPARE(manifest.value(QStringLiteral("dataHome")).toString(), area.options.dataHome);
        QCOMPARE(manifest.value(QStringLiteral("configHome")).toString(), area.options.configHome);
        QVERIFY(manifest.value(QStringLiteral("gnomeIntegration")).toArray().isEmpty());
        QCOMPARE(manifest.value(QStringLiteral("plasmaIntegration")).toArray().size(), expectedPlasmaPayloads.size());
        QVERIFY(!QFileInfo::exists(InstallManager::gnomeExtensionPath(area.options.dataHome)));
        QVERIFY(!QFileInfo::exists(InstallManager::legacyLauncherPath(area.options.dataHome)));
        const auto files = manifest.value(QStringLiteral("files")).toArray();
        QCOMPARE(files.size(), expectedPayloads.size());
        for (const auto &value : files) {
            const auto object = value.toObject();
            const auto relative = object.value(QStringLiteral("path")).toString();
            QVERIFY(expectedPayloads.contains(relative));
            QCOMPARE(object.value(QStringLiteral("sha256")).toString().toLatin1(), sha256(area.path(relative)));
        }
        const auto launcher = manifest.value(QStringLiteral("autostart")).toObject();
        QCOMPARE(launcher.value(QStringLiteral("path")).toString(), InstallManager::launcherPath(area.options.configHome));
        QCOMPARE(launcher.value(QStringLiteral("sha256")).toString().toLatin1(), sha256(InstallManager::launcherPath(area.options.configHome)));
        const auto desktop = readFile(InstallManager::launcherPath(area.options.configHome));
        QVERIFY(desktop.contains("Type=Application\n"));
        QVERIFY(desktop.contains("Terminal=false\n"));
        QVERIFY(desktop.contains("NoDisplay=true\n"));
        QVERIFY(desktop.contains("./desktop-monitor-manage session-start\n"));
        QVERIFY(!desktop.contains("sh -c"));
        QVERIFY(!desktop.contains("X-GNOME-Autostart"));
    }

    void legacySchemaOneMigratesInOneManagedRootAndPreservesVersionOne()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(makeLegacy(area));
        const QString v1Config = QDir(area.options.configHome).filePath(QStringLiteral("sage-cyberpunk/site.json"));
        const QString v1Unit = QDir(area.options.configHome).filePath(QStringLiteral("systemd/user/sage-hologram-hud.service"));
        const QString v1Menu = QDir(area.options.dataHome).filePath(QStringLiteral("applications/sage-cyberdeck-update.desktop"));
        for (const QString &path : {v1Config, v1Unit, v1Menu}) QVERIFY(writeFile(path, "version one unchanged\n"));
        const QString note = area.path(QStringLiteral("unrelated.txt"));
        QVERIFY(writeFile(note, "user file\n"));
        const auto migrated = InstallManager::install(m_stage, area.options);
        QVERIFY2(migrated.ok, qPrintable(migrated.message));
        verifyInstalled(area.options, m_stage);
        QVERIFY(!QFileInfo::exists(area.path(legacyPayloads().last())));
        QVERIFY(!QFileInfo::exists(InstallManager::legacyLauncherPath(area.options.dataHome)));
        QCOMPARE(QJsonDocument::fromJson(readFile(InstallManager::manifestPath(area.options.prefix))).object()
                     .value(QStringLiteral("schemaVersion")).toInt(), 5);
        QVERIFY(InstallManager::uninstall(area.options).ok);
        for (const QString &path : {v1Config, v1Unit, v1Menu}) QCOMPARE(readFile(path), QByteArray("version one unchanged\n"));
        QCOMPARE(readFile(note), QByteArray("user file\n"));
    }

    void currentInstalledManagerCanUninstallLegacySchemaOneWithoutSource()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(makeLegacy(area));
        const auto removed = run(area.path(QStringLiteral("bin/desktop-monitor-manage")),
            {QStringLiteral("uninstall"), QStringLiteral("--files-only"), QStringLiteral("--data-home"), area.options.dataHome,
             QStringLiteral("--config-home"), area.options.configHome}, isolatedEnvironment(area.root.path(), area.options.dataHome));
        QVERIFY2(removed.started && removed.finished && removed.code == 0, removed.output.constData());
        QVERIFY(!QFileInfo::exists(InstallManager::manifestPath(area.options.prefix)));
        QVERIFY(!QFileInfo::exists(InstallManager::legacyLauncherPath(area.options.dataHome)));
        for (const QString &relative : legacyPayloads()) QVERIFY(!QFileInfo::exists(area.path(relative)));
    }

    void schemaTwoMigrationAddsPackagesAndPreservesExistingSettings_data()
    {
        QTest::addColumn<bool>("gnome");
        QTest::newRow("kde") << false;
        QTest::newRow("gnome-integration-already-owned") << true;
    }
    void schemaTwoMigrationAddsPackagesAndPreservesExistingSettings()
    {
        QFETCH(bool, gnome); CaseDirectory area; QVERIFY(area.root.isValid()); QVERIFY(makeSchemaTwo(area, gnome));
        const QString settings = QDir(area.options.configHome).filePath(QStringLiteral("plasma-org.kde.plasma.desktop-appletsrc"));
        const QString v1Theme = QDir(area.options.dataHome).filePath(QStringLiteral("plasma/desktoptheme/sage-tron/widgets/panel-background.svg"));
        const QString unrelated = QDir(area.options.dataHome).filePath(QStringLiteral("plasma/layout-templates/another-panel/contents/layout.js"));
        for (const QString &path : {settings, v1Theme, unrelated}) QVERIFY(writeFile(path, "user configuration unchanged\n"));
        const auto migrated = InstallManager::install(m_stage, area.options);
        QVERIFY2(migrated.ok, qPrintable(migrated.message)); verifyInstalled(area.options, m_stage);
        const auto manifest = QJsonDocument::fromJson(readFile(InstallManager::manifestPath(area.options.prefix))).object();
        QCOMPARE(manifest.value(QStringLiteral("schemaVersion")).toInt(), 5);
        QCOMPARE(manifest.value(QStringLiteral("plasmaIntegration")).toArray().size(), expectedPlasmaPayloads.size());
        QCOMPARE(manifest.value(QStringLiteral("gnomeIntegration")).toArray().size(), gnome ? 6 : 0);
        QVERIFY(InstallManager::uninstall(area.options).ok);
        for (const QString &path : {settings, v1Theme, unrelated}) QCOMPARE(readFile(path), QByteArray("user configuration unchanged\n"));
        QVERIFY(!QFileInfo::exists(InstallManager::plasmaThemePath(area.options.dataHome)));
        QVERIFY(!QFileInfo::exists(InstallManager::plasmaPanelTemplatePath(area.options.dataHome)));
    }

    void currentInstalledManagerCanUninstallSchemaTwoWithoutSource()
    {
        CaseDirectory area; QVERIFY(area.root.isValid()); QVERIFY(makeSchemaTwo(area));
        const auto removed = run(area.path(QStringLiteral("bin/desktop-monitor-manage")),
            {QStringLiteral("uninstall"), QStringLiteral("--files-only"), QStringLiteral("--data-home"), area.options.dataHome,
             QStringLiteral("--config-home"), area.options.configHome}, isolatedEnvironment(area.root.path(), area.options.dataHome));
        QVERIFY2(removed.started && removed.finished && removed.code == 0, removed.output.constData());
        QVERIFY(!QFileInfo::exists(InstallManager::manifestPath(area.options.prefix)));
        QVERIFY(!QFileInfo::exists(InstallManager::launcherPath(area.options.configHome)));
        QVERIFY(!QFileInfo::exists(QDir(area.options.dataHome).filePath(QStringLiteral("plasma"))));
        for (const QString &relative : schemaTwoPayloads) QVERIFY(!QFileInfo::exists(area.path(relative)));
    }

    void schemaTwoAllowlistCannotBeExpandedByItsManifest()
    {
        CaseDirectory area; QVERIFY(area.root.isValid()); QVERIFY(makeSchemaTwo(area));
        const QString manifestPath = InstallManager::manifestPath(area.options.prefix);
        const auto original = readFile(manifestPath);
        auto manifest = QJsonDocument::fromJson(original).object();
        auto files = manifest.value(QStringLiteral("files")).toArray();
        const QString extra = expectedPlasmaPayloads.first();
        QVERIFY(writeFile(area.path(extra), "not owned by schema two\n"));
        files.append(QJsonObject{{QStringLiteral("path"), extra},
            {QStringLiteral("sha256"), QString::fromLatin1(sha256(area.path(extra)))},
            {QStringLiteral("permissions"), int(ownedMode(false))}});
        manifest.insert(QStringLiteral("files"), files);
        QVERIFY(writeFile(manifestPath, QJsonDocument(manifest).toJson()));
        QVERIFY(!InstallManager::install(m_stage, area.options).ok); QVERIFY(!InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(area.path(extra)), QByteArray("not owned by schema two\n"));
        QVERIFY(!QFileInfo::exists(InstallManager::plasmaThemePath(area.options.dataHome)));
        QVERIFY(writeFile(manifestPath, original)); QVERIFY(InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(area.path(extra)), QByteArray("not owned by schema two\n"));
    }

    void schemaTwoMigrationRollsBackPackagesWhenManifestCommitFails()
    {
        CaseDirectory area; QVERIFY(area.root.isValid()); QVERIFY(makeSchemaTwo(area, false, true));
        const auto before = readFile(InstallManager::manifestPath(area.options.prefix));
        const auto autostart = readFile(InstallManager::launcherPath(area.options.configHome));
        const QString tinyStage = QDir(area.root.path()).filePath(QStringLiteral("tiny-plasma-stage"));
        for (const QString &relative : expectedPayloads) {
            const QString path = QDir(tinyStage).filePath(relative);
            QVERIFY(writeFile(path, "native fixture\n"));
            QVERIFY(QFile::setPermissions(path, ownedMode(relative.startsWith(QStringLiteral("bin/")))));
        }
        const auto attempted = run(m_manager, {QStringLiteral("install"), QStringLiteral("--from"), tinyStage,
            QStringLiteral("--prefix"), area.options.prefix, QStringLiteral("--data-home"), area.options.dataHome,
            QStringLiteral("--config-home"), area.options.configHome}, isolatedEnvironment(area.root.path(), area.options.dataHome), 15000, 1024);
        QVERIFY2(attempted.started && attempted.finished && attempted.code != 0, attempted.output.constData());
        QVERIFY2(attempted.output.contains("rolled back"), attempted.output.constData());
        QCOMPARE(readFile(InstallManager::manifestPath(area.options.prefix)), before);
        QCOMPARE(readFile(InstallManager::launcherPath(area.options.configHome)), autostart);
        for (const QString &relative : schemaTwoPayloads) QCOMPARE(readFile(area.path(relative)), QByteArray("schema two fixture\n"));
        for (const QString &relative : expectedPlasmaPayloads) QVERIFY(!QFileInfo::exists(area.path(relative)));
        QVERIFY(!QFileInfo::exists(InstallManager::plasmaThemePath(area.options.dataHome)));
        QVERIFY(!QFileInfo::exists(InstallManager::plasmaPanelTemplatePath(area.options.dataHome)));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void schemaThreeUpgradePreservesPlasmaAndAddsOnlyOwnedGnomeAssets_data()
    {
        QTest::addColumn<bool>("gnome"); QTest::newRow("plasma-install") << false; QTest::newRow("existing-gnome-bridge") << true;
    }
    void schemaThreeUpgradePreservesPlasmaAndAddsOnlyOwnedGnomeAssets()
    {
        QFETCH(bool,gnome); CaseDirectory area; QVERIFY(area.root.isValid()); QVERIFY(makeSchemaThree(area,gnome));
        QHash<QString,QByteArray> plasmaBefore;
        for (const auto &relative : expectedPlasmaPayloads) plasmaBefore.insert(relative,sha256(QDir(area.options.dataHome).filePath(relative.mid(6))));
        const QString settings=QDir(area.options.configHome).filePath(QStringLiteral("plasmarc"));
        const QString preferences=QDir(area.options.configHome).filePath(QStringLiteral("desktop-monitor-v2/gnome-taskbar.json"));
        const QString unrelated=QDir(area.options.dataHome).filePath(QStringLiteral("gnome-shell/extensions/user@example.local/extension.js"));
        for (const auto &path : {settings,preferences,unrelated}) QVERIFY(writeFile(path,"existing user data\n"));
        const auto upgraded=InstallManager::install(m_stage,area.options); QVERIFY2(upgraded.ok,qPrintable(upgraded.message));
        verifyInstalled(area.options,m_stage);
        const auto manifest=QJsonDocument::fromJson(readFile(InstallManager::manifestPath(area.options.prefix))).object();
        QCOMPARE(manifest.value(QStringLiteral("schemaVersion")).toInt(),5);
        QCOMPARE(manifest.value(QStringLiteral("files")).toArray().size(),24);
        QCOMPARE(manifest.value(QStringLiteral("gnomeIntegration")).toArray().size(),gnome ? 6 : 0);
        for (const auto &relative : expectedPlasmaPayloads) QCOMPARE(sha256(QDir(area.options.dataHome).filePath(relative.mid(6))),plasmaBefore.value(relative));
        QVERIFY(InstallManager::uninstall(area.options).ok);
        for (const auto &path : {settings,preferences,unrelated}) QCOMPARE(readFile(path),QByteArray("existing user data\n"));
    }

    void currentInstalledManagerCanUninstallSchemaThreeWithoutSource_data()
    {
        QTest::addColumn<bool>("gnome"); QTest::newRow("plasma") << false; QTest::newRow("gnome") << true;
    }
    void currentInstalledManagerCanUninstallSchemaThreeWithoutSource()
    {
        QFETCH(bool,gnome); CaseDirectory area; QVERIFY(area.root.isValid()); QVERIFY(makeSchemaThree(area,gnome));
        const auto removed=run(area.path(QStringLiteral("bin/desktop-monitor-manage")),{QStringLiteral("uninstall"), QStringLiteral("--files-only"),QStringLiteral("--data-home"),area.options.dataHome,
            QStringLiteral("--config-home"),area.options.configHome},isolatedEnvironment(area.root.path(),area.options.dataHome));
        QVERIFY2(removed.started && removed.finished && removed.code==0,removed.output.constData());
        QVERIFY(!QFileInfo::exists(InstallManager::manifestPath(area.options.prefix)));
        for (const auto &relative : schemaThreePayloads) QVERIFY(!QFileInfo::exists(area.path(relative)));
        QVERIFY(!QFileInfo::exists(InstallManager::gnomeExtensionPath(area.options.dataHome)));
        QVERIFY(!QFileInfo::exists(InstallManager::plasmaThemePath(area.options.dataHome)));
    }

    void schemaThreeCannotClaimNewTaskbarAssets_data()
    {
        QTest::addColumn<bool>("external"); QTest::newRow("prefix-allowlist") << false; QTest::newRow("gnome-allowlist") << true;
    }
    void schemaThreeCannotClaimNewTaskbarAssets()
    {
        QFETCH(bool,external); CaseDirectory area; QVERIFY(area.root.isValid()); QVERIFY(makeSchemaThree(area,true));
        const QString path=InstallManager::manifestPath(area.options.prefix); const auto before=readFile(path);
        auto manifest=QJsonDocument::fromJson(before).object(); const QString key=external ? QStringLiteral("gnomeIntegration") : QStringLiteral("files");
        auto entries=manifest.value(key).toArray(); const auto relative=newGnomePayloads.first();
        const QString target=external ? QDir(area.options.dataHome).filePath(relative.mid(6)) : area.path(relative);
        QVERIFY(writeFile(target,"foreign taskbar file\n"));
        entries.append(QJsonObject{{QStringLiteral("path"),external ? target : relative},{QStringLiteral("sha256"),QString::fromLatin1(sha256(target))},
            {QStringLiteral("permissions"),int(ownedMode(false))}});
        manifest.insert(key,entries); QVERIFY(writeFile(path,QJsonDocument(manifest).toJson()));
        QVERIFY(!InstallManager::install(m_stage,area.options).ok); QVERIFY(!InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(target),QByteArray("foreign taskbar file\n"));
        QVERIFY(writeFile(path,before)); QVERIFY(InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(target),QByteArray("foreign taskbar file\n"));
    }

    void schemaThreeExtensionUpgradeRollsBackOnManifestWriteFailure()
    {
        CaseDirectory area; QVERIFY(area.root.isValid()); QVERIFY(makeSchemaThree(area,true,true));
        const auto before=readFile(InstallManager::manifestPath(area.options.prefix));
        const QString extension=InstallManager::gnomeExtensionPath(area.options.dataHome);
        QHash<QString,QByteArray> oldFiles;
        for (const auto &name : {QStringLiteral("extension.js"),QStringLiteral("metadata.json"),QStringLiteral("install.json")}) oldFiles.insert(name,readFile(QDir(extension).filePath(name)));
        const QString tinyStage=QDir(area.root.path()).filePath(QStringLiteral("tiny-schema-four"));
        for (const auto &relative : expectedPayloads) {
            const auto path=QDir(tinyStage).filePath(relative); QVERIFY(writeFile(path,"new fixture\n"));
            QVERIFY(QFile::setPermissions(path,ownedMode(relative.startsWith(QStringLiteral("bin/")))));
        }
        const auto attempted=run(m_manager,{QStringLiteral("install"),QStringLiteral("--from"),tinyStage,QStringLiteral("--prefix"),area.options.prefix,
            QStringLiteral("--data-home"),area.options.dataHome,QStringLiteral("--config-home"),area.options.configHome},
            isolatedEnvironment(area.root.path(),area.options.dataHome),15000,1024);
        QVERIFY2(attempted.started && attempted.finished && attempted.code!=0,attempted.output.constData());
        QVERIFY2(attempted.output.contains("rolled back"),attempted.output.constData());
        QCOMPARE(readFile(InstallManager::manifestPath(area.options.prefix)),before);
        for (auto it=oldFiles.cbegin();it!=oldFiles.cend();++it) QCOMPARE(readFile(QDir(extension).filePath(it.key())),it.value());
        for (const auto &relative : newGnomePayloads) {
            QVERIFY(!QFileInfo::exists(area.path(relative))); QVERIFY(!QFileInfo::exists(QDir(area.options.dataHome).filePath(relative.mid(6))));
        }
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void newGnomeAssetsCannotOverwriteForeignFilesDuringUpgrade_data()
    {
        QTest::addColumn<bool>("external"); QTest::newRow("prefix") << false; QTest::newRow("external") << true;
    }
    void newGnomeAssetsCannotOverwriteForeignFilesDuringUpgrade()
    {
        QFETCH(bool,external); CaseDirectory area; QVERIFY(area.root.isValid()); QVERIFY(makeSchemaThree(area,true));
        const QString path=InstallManager::manifestPath(area.options.prefix); const auto before=readFile(path);
        const QString relative=newGnomePayloads.first(); const QString target=external ? QDir(area.options.dataHome).filePath(relative.mid(6)) : area.path(relative);
        QVERIFY(writeFile(target,"foreign module\n")); QVERIFY(!InstallManager::install(m_stage,area.options).ok);
        QCOMPARE(readFile(path),before); QCOMPARE(readFile(target),QByteArray("foreign module\n"));
        QVERIFY(InstallManager::uninstall(area.options).ok); QCOMPARE(readFile(target),QByteArray("foreign module\n"));
    }

    void legacyModifiedFilesCannotBeRemovedByMigration_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::newRow("legacy-menu") << QStringLiteral("menu");
        QTest::newRow("legacy-svg") << QStringLiteral("svg");
    }
    void legacyModifiedFilesCannotBeRemovedByMigration()
    {
        QFETCH(QString, kind);
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(makeLegacy(area));
        const QString target = kind == QStringLiteral("menu") ? InstallManager::legacyLauncherPath(area.options.dataHome)
                                                              : area.path(legacyPayloads().last());
        const auto original = readFile(target);
        const auto mode = QFile::permissions(target);
        const auto before = readFile(InstallManager::manifestPath(area.options.prefix));
        QVERIFY(writeFile(target, original + "modified\n")); QVERIFY(QFile::setPermissions(target, mode));
        QVERIFY(!InstallManager::install(m_stage, area.options).ok);
        QVERIFY(!InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(InstallManager::manifestPath(area.options.prefix)), before);
        QVERIFY(!QFileInfo::exists(InstallManager::launcherPath(area.options.configHome)));
        QVERIFY(writeFile(target, original)); QVERIFY(QFile::setPermissions(target, mode));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void migrationRollsBackLegacyRemovalsWhenManifestCommitFails()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(makeLegacy(area, true));
        const auto before = readFile(InstallManager::manifestPath(area.options.prefix));
        const auto menuBefore = readFile(InstallManager::legacyLauncherPath(area.options.dataHome));
        const auto iconBefore = readFile(area.path(legacyPayloads().last()));
        const QString tinyStage = QDir(area.root.path()).filePath(QStringLiteral("tiny-native-stage"));
        for (const QString &relative : expectedPayloads) {
            const QString path = QDir(tinyStage).filePath(relative);
            QVERIFY(writeFile(path, "native fixture\n"));
            QVERIFY(QFile::setPermissions(path, ownedMode(relative.startsWith(QStringLiteral("bin/")))));
        }
        const auto attempted = run(m_manager, {QStringLiteral("install"), QStringLiteral("--from"), tinyStage,
            QStringLiteral("--prefix"), area.options.prefix, QStringLiteral("--data-home"), area.options.dataHome,
            QStringLiteral("--config-home"), area.options.configHome},
            isolatedEnvironment(area.root.path(), area.options.dataHome), 15000, 1024);
        QVERIFY2(attempted.started && attempted.finished && attempted.code != 0, attempted.output.constData());
        QVERIFY2(attempted.output.contains("rolled back"), attempted.output.constData());
        QCOMPARE(readFile(InstallManager::manifestPath(area.options.prefix)), before);
        QCOMPARE(readFile(InstallManager::legacyLauncherPath(area.options.dataHome)), menuBefore);
        QCOMPARE(readFile(area.path(legacyPayloads().last())), iconBefore);
        for (const QString &relative : legacyPayloads().mid(0, 6)) QCOMPARE(readFile(area.path(relative)), QByteArray("#!/bin/sh\nexit 0\n"));
        QVERIFY(!QFileInfo::exists(InstallManager::launcherPath(area.options.configHome)));
        QVERIFY(!QFileInfo::exists(area.path(expectedPayloads.last())));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void gnomeIntegrationUsesCurrentUserPathsAndPreservesOtherExtensions()
    {
        ScopedDesktop desktop("ubuntu:GNOME");
        CaseDirectory area; QVERIFY(area.root.isValid());
        const QString unrelated = QDir(area.options.dataHome).filePath(QStringLiteral("gnome-shell/extensions/other@example.local/extension.js"));
        QVERIFY(writeFile(unrelated, "unrelated extension\n"));
        const auto installed = InstallManager::install(m_stage, area.options);
        QVERIFY2(installed.ok, qPrintable(installed.message));
        QVERIFY(installed.message.contains(QStringLiteral("No extension settings were changed")));
        const QString directory = InstallManager::gnomeExtensionPath(area.options.dataHome);
        for (const QString &name : {QStringLiteral("extension.js"), QStringLiteral("metadata.json")})
            QCOMPARE(readFile(QDir(directory).filePath(name)), readFile(area.path(QStringLiteral("share/gnome-shell/extensions/")
                + InstallManager::gnomeExtensionId() + QLatin1Char('/') + name)));
        const auto config = QJsonDocument::fromJson(readFile(QDir(directory).filePath(QStringLiteral("install.json")))).object();
        QCOMPARE(config.size(), 1);
        QCOMPARE(config.value(QStringLiteral("executable")).toString(), area.path(expectedPayloads.first()));
        const auto manifest = QJsonDocument::fromJson(readFile(InstallManager::manifestPath(area.options.prefix))).object();
        QCOMPARE(manifest.value(QStringLiteral("gnomeIntegration")).toArray().size(), 6);
        QVERIFY(InstallManager::uninstall(area.options).ok);
        QVERIFY(!QFileInfo::exists(directory));
        QCOMPARE(readFile(unrelated), QByteArray("unrelated extension\n"));
    }

    void gnomeForeignAndModifiedIntegrationFilesArePreserved()
    {
        ScopedDesktop desktop("GNOME");
        CaseDirectory area; QVERIFY(area.root.isValid());
        const QString target = QDir(InstallManager::gnomeExtensionPath(area.options.dataHome)).filePath(QStringLiteral("install.json"));
        QVERIFY(writeFile(target, "foreign config\n"));
        QVERIFY(!InstallManager::install(m_stage, area.options).ok);
        QCOMPARE(readFile(target), QByteArray("foreign config\n"));
        QVERIFY(!QFileInfo::exists(area.path(expectedPayloads.first())));
        QVERIFY(QFile::remove(target));
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const auto original = readFile(target);
        const auto mode = QFile::permissions(target);
        QVERIFY(writeFile(target, original + "modified\n")); QVERIFY(QFile::setPermissions(target, mode));
        QVERIFY(!InstallManager::install(m_stage, area.options).ok);
        QVERIFY(!InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(target), original + "modified\n");
        QVERIFY(writeFile(target, original)); QVERIFY(QFile::setPermissions(target, mode));
        { ScopedDesktop kde("KDE"); QVERIFY(InstallManager::install(m_stage, area.options).ok); }
        QVERIFY(QFileInfo::exists(target));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void tamperedGnomeManifestCannotRemoveAnUnrelatedExtension()
    {
        ScopedDesktop desktop("GNOME");
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString external = QDir(area.options.dataHome).filePath(QStringLiteral("gnome-shell/extensions/unrelated@example.local/extension.js"));
        QVERIFY(writeFile(external, "unrelated extension\n"));
        const QString manifestPath = InstallManager::manifestPath(area.options.prefix);
        const auto original = readFile(manifestPath);
        auto manifest = QJsonDocument::fromJson(original).object();
        auto entries = manifest.value(QStringLiteral("gnomeIntegration")).toArray();
        auto altered = entries[0].toObject();
        altered.insert(QStringLiteral("path"), external);
        entries[0] = altered;
        manifest.insert(QStringLiteral("gnomeIntegration"), entries);
        QVERIFY(writeFile(manifestPath, QJsonDocument(manifest).toJson()));
        QVERIFY(!InstallManager::uninstall(area.options).ok);
        QVERIFY(!InstallManager::install(m_stage, area.options).ok);
        QCOMPARE(readFile(external), QByteArray("unrelated extension\n"));
        verifyInstalled(area.options, m_stage);
        QVERIFY(writeFile(manifestPath, original));
        QVERIFY(InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(external), QByteArray("unrelated extension\n"));
    }

    void plasmaPackagesInstallWithoutActivatingOrCreatingAPanel_data()
    {
        QTest::addColumn<QByteArray>("desktop");
        QTest::newRow("kde") << QByteArray("KDE");
        QTest::newRow("ubuntu-gnome") << QByteArray("ubuntu:GNOME");
        QTest::newRow("other-desktop") << QByteArray("XFCE");
    }
    void plasmaPackagesInstallWithoutActivatingOrCreatingAPanel()
    {
        QFETCH(QByteArray, desktop); ScopedDesktop selected(desktop); CaseDirectory area; QVERIFY(area.root.isValid());
        const QString appearance = QDir(area.options.configHome).filePath(QStringLiteral("plasmarc"));
        const QString panels = QDir(area.options.configHome).filePath(QStringLiteral("plasma-org.kde.plasma.desktop-appletsrc"));
        const QString shellOverride = QDir(area.options.dataHome).filePath(QStringLiteral("plasma/shells/org.kde.plasma.desktop/contents/views/Panel.qml"));
        const QString v1Theme = QDir(area.options.dataHome).filePath(QStringLiteral("plasma/desktoptheme/sage-tron/plasmarc"));
        for (const QString &path : {appearance, panels, shellOverride, v1Theme}) QVERIFY(writeFile(path, "existing desktop settings\n"));
        const auto result = InstallManager::install(m_stage, area.options); QVERIFY2(result.ok, qPrintable(result.message));
        verifyInstalled(area.options, m_stage);
        QVERIFY(result.message.contains(QStringLiteral("No appearance or panel settings were changed")));
        QVERIFY(result.message.contains(QStringLiteral("no panel was created")));
        const auto manifest = QJsonDocument::fromJson(readFile(InstallManager::manifestPath(area.options.prefix))).object();
        const auto entries = manifest.value(QStringLiteral("plasmaIntegration")).toArray();
        QCOMPARE(entries.size(), expectedPlasmaPayloads.size());
        for (const auto &entryValue : entries) {
            const auto entry = entryValue.toObject(); const auto path = entry.value(QStringLiteral("path")).toString();
            QVERIFY(path.startsWith(area.options.dataHome + QStringLiteral("/plasma/")));
            QCOMPARE(entry.value(QStringLiteral("sha256")).toString().toLatin1(), sha256(path));
        }
        QVERIFY(InstallManager::uninstall(area.options).ok);
        for (const QString &path : {appearance, panels, shellOverride, v1Theme}) QCOMPARE(readFile(path), QByteArray("existing desktop settings\n"));
        QVERIFY(!QFileInfo::exists(InstallManager::plasmaThemePath(area.options.dataHome)));
        QVERIFY(!QFileInfo::exists(InstallManager::plasmaPanelTemplatePath(area.options.dataHome)));
    }

    void plasmaPackageConflictsArePreserved_data()
    {
        QTest::addColumn<bool>("panel"); QTest::addColumn<bool>("modified");
        QTest::newRow("foreign-theme") << false << false;
        QTest::newRow("foreign-panel-template") << true << false;
        QTest::newRow("modified-owned-theme") << false << true;
        QTest::newRow("modified-owned-panel-template") << true << true;
    }
    void plasmaUninstallPreservesExtraUserFilesInsideOwnedPackages()
    {
        CaseDirectory area; QVERIFY(area.root.isValid()); QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString themeNote = QDir(InstallManager::plasmaThemePath(area.options.dataHome)).filePath(QStringLiteral("user-notes.txt"));
        const QString panelNote = QDir(InstallManager::plasmaPanelTemplatePath(area.options.dataHome)).filePath(QStringLiteral("contents/user-notes.txt"));
        for (const auto &path : {themeNote, panelNote}) QVERIFY(writeFile(path, "user file outside owned allowlist\n"));
        QVERIFY(InstallManager::uninstall(area.options).ok);
        for (const auto &path : {themeNote, panelNote}) QCOMPARE(readFile(path), QByteArray("user file outside owned allowlist\n"));
        for (const auto &relative : expectedPlasmaPayloads)
            QVERIFY(!QFileInfo::exists(QDir(area.options.dataHome).filePath(relative.mid(6))));
    }
    void plasmaPackageConflictsArePreserved()
    {
        QFETCH(bool, panel); QFETCH(bool, modified); CaseDirectory area; QVERIFY(area.root.isValid());
        if (modified) QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString relative = panel ? expectedPlasmaPayloads.last() : expectedPlasmaPayloads.first();
        const QString target = QDir(area.options.dataHome).filePath(relative.mid(6));
        const auto original = readFile(target); const auto manifest = readFile(InstallManager::manifestPath(area.options.prefix));
        const auto binary = sha256(area.path(expectedPayloads.first()));
        QVERIFY(writeFile(target, "user-managed package contents\n")); QVERIFY(QFile::setPermissions(target, ownedMode(false)));
        QVERIFY(!InstallManager::install(m_stage, area.options).ok);
        if (modified) QVERIFY(!InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(target), QByteArray("user-managed package contents\n"));
        QCOMPARE(readFile(InstallManager::manifestPath(area.options.prefix)), manifest);
        QCOMPARE(sha256(area.path(expectedPayloads.first())), binary);
        if (modified) {
            QVERIFY(writeFile(target, original)); QVERIFY(QFile::setPermissions(target, ownedMode(false)));
            QVERIFY(InstallManager::uninstall(area.options).ok);
        }
    }

    void plasmaManifestCannotEscapeItsExactPackagePaths_data()
    {
        QTest::addColumn<QString>("change");
        QTest::newRow("unrelated-package") << QStringLiteral("unrelated");
        QTest::newRow("path-traversal") << QStringLiteral("traversal");
        QTest::newRow("duplicate-owned-path") << QStringLiteral("duplicate");
        QTest::newRow("missing-record") << QStringLiteral("missing");
    }
    void plasmaManifestCannotEscapeItsExactPackagePaths()
    {
        QFETCH(QString, change); CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString external = QDir(area.options.dataHome).filePath(QStringLiteral("plasma/desktoptheme/unrelated-theme/metadata.json"));
        QVERIFY(writeFile(external, "unrelated theme\n"));
        const QString path = InstallManager::manifestPath(area.options.prefix); const auto before = readFile(path);
        auto manifest = QJsonDocument::fromJson(before).object(); auto entries = manifest.value(QStringLiteral("plasmaIntegration")).toArray();
        if (change == QStringLiteral("missing")) entries.removeLast();
        else {
            auto entry = entries[0].toObject();
            entry.insert(QStringLiteral("path"), change == QStringLiteral("unrelated") ? external
                : change == QStringLiteral("traversal") ? InstallManager::plasmaThemePath(area.options.dataHome) + QStringLiteral("/../unrelated-theme/metadata.json")
                : entries[1].toObject().value(QStringLiteral("path")).toString());
            entries[0] = entry;
        }
        manifest.insert(QStringLiteral("plasmaIntegration"), entries); QVERIFY(writeFile(path, QJsonDocument(manifest).toJson()));
        QVERIFY(!InstallManager::install(m_stage, area.options).ok); QVERIFY(!InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(external), QByteArray("unrelated theme\n")); verifyInstalled(area.options, m_stage);
        QVERIFY(writeFile(path, before)); QVERIFY(InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(external), QByteArray("unrelated theme\n"));
    }

    void plasmaPackageRootSymlinksAreNotFollowed_data()
    {
        QTest::addColumn<bool>("panel");
        QTest::newRow("theme") << false; QTest::newRow("panel-template") << true;
    }
    void plasmaPackageRootSymlinksAreNotFollowed()
    {
        QFETCH(bool, panel); CaseDirectory area; QVERIFY(area.root.isValid());
        const QString destination = panel ? InstallManager::plasmaPanelTemplatePath(area.options.dataHome)
                                          : InstallManager::plasmaThemePath(area.options.dataHome);
        const QString external = QDir(area.root.path()).filePath(QStringLiteral("external-package"));
        QVERIFY(writeFile(QDir(external).filePath(QStringLiteral("metadata.json")), "preserve linked package\n"));
        QVERIFY(QDir().mkpath(QFileInfo(destination).absolutePath())); QVERIFY(QFile::link(external, destination));
        QVERIFY(!InstallManager::install(m_stage, area.options).ok);
        QCOMPARE(readFile(QDir(external).filePath(QStringLiteral("metadata.json"))), QByteArray("preserve linked package\n"));
        QVERIFY(!QFileInfo::exists(InstallManager::manifestPath(area.options.prefix)));
        QVERIFY(!QFileInfo::exists(area.path(expectedPayloads.first())));
    }

    void repeatedInstallUpgradeAndUninstallPreserveUnrelatedFiles()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString note = area.path(QStringLiteral("notes-owned-by-user.txt"));
        QVERIFY(writeFile(note, "do not remove\n"));
        const QString config = QDir(area.root.path()).filePath(QStringLiteral("config/DesktopMonitor/DesktopMonitorV2.ini"));
        QVERIFY(writeFile(config, "[network]\ninternetEnabled=false\n"));
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString newer = QDir(area.root.path()).filePath(QStringLiteral("new-staged-tree"));
        QVERIFY(copyTree(m_stage, newer));
        const auto integrationFile = expectedPayloads.last();
        QVERIFY(writeFile(QDir(newer).filePath(integrationFile), readFile(QDir(newer).filePath(integrationFile)) + "\n "));
        const auto upgraded = InstallManager::install(newer, area.options);
        QVERIFY2(upgraded.ok, qPrintable(upgraded.message));
        verifyInstalled(area.options, newer);
        QCOMPARE(readFile(note), QByteArray("do not remove\n"));
        const auto removed = InstallManager::uninstall(area.options);
        QVERIFY2(removed.ok, qPrintable(removed.message));
        for (const auto &relative : expectedPayloads) QVERIFY(!QFileInfo::exists(area.path(relative)));
        QVERIFY(!QFileInfo::exists(InstallManager::manifestPath(area.options.prefix)));
        QVERIFY(!QFileInfo::exists(InstallManager::launcherPath(area.options.configHome)));
        QCOMPARE(readFile(note), QByteArray("do not remove\n"));
        QCOMPARE(readFile(config), QByteArray("[network]\ninternetEnabled=false\n"));
    }

    void modifiedOwnedFilesPreventPartialUpgradeAndRemoval_data()
    {
        QTest::addColumn<QString>("kind");
        QTest::newRow("payload") << QStringLiteral("payload");
        QTest::newRow("launcher") << QStringLiteral("launcher");
    }
    void modifiedOwnedFilesPreventPartialUpgradeAndRemoval()
    {
        QFETCH(QString, kind);
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString target = kind == QStringLiteral("payload")
            ? area.path(expectedPayloads.first()) : InstallManager::launcherPath(area.options.configHome);
        const QByteArray original = readFile(target);
        const auto originalMode = QFile::permissions(target);
        const QByteArray edited = original + "\nuser modification\n";
        QVERIFY(writeFile(target, edited));
        QVERIFY(QFile::setPermissions(target, originalMode));
        const QByteArray untouched = sha256(area.path(expectedPayloads[1]));
        QVERIFY(!InstallManager::install(m_stage, area.options).ok);
        QVERIFY(!InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(target), edited);
        QCOMPARE(sha256(area.path(expectedPayloads[1])), untouched);
        QVERIFY(QFileInfo::exists(InstallManager::manifestPath(area.options.prefix)));
        QVERIFY(QFileInfo::exists(InstallManager::launcherPath(area.options.configHome)));
        QVERIFY(writeFile(target, original)); QVERIFY(QFile::setPermissions(target, originalMode));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void foreignFilesAreNotOverwritten_data()
    {
        QTest::addColumn<bool>("launcher");
        QTest::newRow("payload") << false;
        QTest::newRow("launcher") << true;
    }
    void foreignFilesAreNotOverwritten()
    {
        QFETCH(bool, launcher);
        CaseDirectory area; QVERIFY(area.root.isValid());
        const QString foreign = launcher ? InstallManager::launcherPath(area.options.configHome) : area.path(expectedPayloads.first());
        QVERIFY(writeFile(foreign, "foreign owner\n"));
        const auto result = InstallManager::install(m_stage, area.options);
        QVERIFY(!result.ok);
        QCOMPARE(readFile(foreign), QByteArray("foreign owner\n"));
        QVERIFY(!QFileInfo::exists(InstallManager::manifestPath(area.options.prefix)));
        QVERIFY(!QFileInfo::exists(area.path(expectedPayloads[1])));
    }

    void missingOrLinkedSourcePayloadCannotPartiallyInstall()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        const QString source = QDir(area.root.path()).filePath(QStringLiteral("incomplete-stage"));
        QVERIFY(copyTree(m_stage, source));
        const QString missing = QDir(source).filePath(expectedPayloads[1]);
        QVERIFY(QFile::remove(missing));
        QVERIFY(!InstallManager::install(source, area.options).ok);
        QVERIFY(!QFileInfo::exists(InstallManager::manifestPath(area.options.prefix)));
        const QString external = QDir(area.root.path()).filePath(QStringLiteral("external-payload"));
        QVERIFY(writeFile(external, "do not follow\n"));
        QVERIFY(QFile::link(external, missing));
        QVERIFY(!InstallManager::install(source, area.options).ok);
        QCOMPARE(readFile(external), QByteArray("do not follow\n"));
        QVERIFY(!QFileInfo::exists(area.path(expectedPayloads.first())));
    }

    void symlinkParentsAndReplacedPayloadsAreNotFollowed()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        const QString outside = QDir(area.root.path()).filePath(QStringLiteral("unrelated-directory"));
        QVERIFY(QDir().mkpath(outside));
        const QString linkedPrefix = QDir(area.root.path()).filePath(QStringLiteral("prefix-link"));
        QVERIFY(QFile::link(outside, linkedPrefix));
        auto linked = area.options; linked.prefix = linkedPrefix;
        QVERIFY(!InstallManager::install(m_stage, linked).ok);
        QVERIFY(QDir(outside).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString victim = area.path(expectedPayloads[1]);
        QVERIFY(QFile::remove(victim));
        const QString external = QDir(outside).filePath(QStringLiteral("outside-file"));
        QVERIFY(writeFile(external, "external data\n"));
        QVERIFY(QFile::link(external, victim));
        QVERIFY(!InstallManager::uninstall(area.options).ok);
        QCOMPARE(readFile(external), QByteArray("external data\n"));
        QVERIFY(QFileInfo::exists(area.path(expectedPayloads.first())));
        QVERIFY(QFile::remove(victim));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void selectedXdgDirectorySymlinksAreNotFollowed_data()
    {
        QTest::addColumn<bool>("config");
        QTest::newRow("data-home-link") << false;
        QTest::newRow("config-home-link") << true;
    }
    void selectedXdgDirectorySymlinksAreNotFollowed()
    {
        QFETCH(bool, config);
        CaseDirectory area; QVERIFY(area.root.isValid());
        const QString outside = QDir(area.root.path()).filePath(QStringLiteral("external-directory"));
        const QString alias = QDir(area.root.path()).filePath(QStringLiteral("selected-root-link"));
        QVERIFY(QDir().mkpath(outside));
        QVERIFY(QFile::link(outside, alias));
        if (config) area.options.configHome = alias; else area.options.dataHome = alias;
        QVERIFY(!InstallManager::install(m_stage, area.options).ok);
        QVERIFY(QDir(outside).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
        QVERIFY(!QFileInfo::exists(area.path(expectedPayloads.first())));
    }

    void symlinkedAccountAncestorResolvesToItsPhysicalDirectory()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        const QString physical = QDir(area.root.path()).filePath(QStringLiteral("physical-account"));
        const QString alias = QDir(area.root.path()).filePath(QStringLiteral("account-alias"));
        QVERIFY(QDir().mkpath(physical));
        QVERIFY(QFile::link(physical, alias));
        area.options.prefix = QDir(alias).filePath(QStringLiteral("application"));
        area.options.dataHome = QDir(alias).filePath(QStringLiteral("user-data"));
        area.options.configHome = QDir(alias).filePath(QStringLiteral("config"));
        const auto installed = InstallManager::install(m_stage, area.options);
        QVERIFY2(installed.ok, qPrintable(installed.message));
        const InstallManager::Options actual{QDir(physical).filePath(QStringLiteral("application")),
                                            QDir(physical).filePath(QStringLiteral("user-data")),
                                            QDir(physical).filePath(QStringLiteral("config"))};
        verifyInstalled(actual, m_stage);
        const auto manifest = QJsonDocument::fromJson(readFile(InstallManager::manifestPath(actual.prefix))).object();
        QCOMPARE(manifest.value(QStringLiteral("prefix")).toString(), actual.prefix);
        QCOMPARE(manifest.value(QStringLiteral("dataHome")).toString(), actual.dataHome);
        QVERIFY(InstallManager::uninstall(area.options).ok);
        QVERIFY(QFileInfo(alias).isSymLink());
        QVERIFY(QFileInfo(physical).isDir());
    }

    void aSecondPrefixCannotTakeOverTheSameAutostartEntry()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const auto originalLauncher = readFile(InstallManager::launcherPath(area.options.configHome));
        auto other = area.options;
        other.prefix = QDir(area.root.path()).filePath(QStringLiteral("second-installation"));
        QVERIFY(!InstallManager::install(m_stage, other).ok);
        QCOMPARE(readFile(InstallManager::launcherPath(area.options.configHome)), originalLauncher);
        QVERIFY(!QFileInfo::exists(InstallManager::manifestPath(other.prefix)));
        QVERIFY(!QFileInfo::exists(QDir(other.prefix).filePath(expectedPayloads.first())));
        verifyInstalled(area.options, m_stage);
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void tamperedManifestCannotEscapeOwnedPaths_data()
    {
        QTest::addColumn<QString>("change");
        QTest::newRow("traversal") << QStringLiteral("traversal");
        QTest::newRow("absolute") << QStringLiteral("absolute");
        QTest::newRow("duplicate") << QStringLiteral("duplicate");
        QTest::newRow("prefix") << QStringLiteral("prefix");
        QTest::newRow("config-home") << QStringLiteral("config");
        QTest::newRow("launcher") << QStringLiteral("launcher");
    }
    void tamperedManifestCannotEscapeOwnedPaths()
    {
        QFETCH(QString, change);
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString external = QDir(area.root.path()).filePath(QStringLiteral("outside-owned-files.txt"));
        QVERIFY(writeFile(external, "preserve outside\n"));
        const QString manifestPath = InstallManager::manifestPath(area.options.prefix);
        const auto original = readFile(manifestPath);
        auto object = QJsonDocument::fromJson(original).object();
        auto files = object.value(QStringLiteral("files")).toArray();
        auto first = files[0].toObject();
        if (change == QStringLiteral("traversal")) first.insert(QStringLiteral("path"), QStringLiteral("../outside-owned-files.txt"));
        else if (change == QStringLiteral("absolute")) first.insert(QStringLiteral("path"), external);
        else if (change == QStringLiteral("duplicate")) first.insert(QStringLiteral("path"), files[1].toObject().value(QStringLiteral("path")));
        else if (change == QStringLiteral("prefix")) object.insert(QStringLiteral("prefix"), area.root.path());
        else if (change == QStringLiteral("config")) object.insert(QStringLiteral("configHome"), area.root.path());
        else if (change == QStringLiteral("launcher")) {
            auto launcher = object.value(QStringLiteral("autostart")).toObject(); launcher.insert(QStringLiteral("path"), external);
            object.insert(QStringLiteral("autostart"), launcher);
        }
        files[0] = first; object.insert(QStringLiteral("files"), files);
        QVERIFY(writeFile(manifestPath, QJsonDocument(object).toJson(QJsonDocument::Compact)));
        QVERIFY(!InstallManager::uninstall(area.options).ok);
        QVERIFY(!InstallManager::install(m_stage, area.options).ok);
        QCOMPARE(readFile(external), QByteArray("preserve outside\n"));
        QVERIFY(QFileInfo::exists(area.path(expectedPayloads.first())));
        QVERIFY(writeFile(manifestPath, original));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void changingRecordedXdgHomesCannotMoveSessionIntegration_data()
    {
        QTest::addColumn<bool>("config");
        QTest::newRow("data-home") << false;
        QTest::newRow("config-home") << true;
    }
    void changingRecordedXdgHomesCannotMoveSessionIntegration()
    {
        QFETCH(bool, config);
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const auto oldLauncher = readFile(InstallManager::launcherPath(area.options.configHome));
        auto changed = area.options;
        if (config) changed.configHome = QDir(area.root.path()).filePath(QStringLiteral("another-config-home"));
        else changed.dataHome = QDir(area.root.path()).filePath(QStringLiteral("another-data-home"));
        QVERIFY(!InstallManager::install(m_stage, changed).ok);
        QVERIFY(!InstallManager::uninstall(changed).ok);
        QCOMPARE(readFile(InstallManager::launcherPath(area.options.configHome)), oldLauncher);
        if (config) QVERIFY(!QFileInfo::exists(InstallManager::launcherPath(changed.configHome)));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void realWriteFailureRollsBackAnUpgrade()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const auto manifestBefore = readFile(InstallManager::manifestPath(area.options.prefix));
        const auto launcherBefore = readFile(InstallManager::launcherPath(area.options.configHome));
        const QString newer = QDir(area.root.path()).filePath(QStringLiteral("rollback-staged-tree"));
        QVERIFY(copyTree(m_stage, newer));
        const QString updatedApp = QDir(newer).filePath(expectedPayloads.first());
        const auto executableMode = QFile::permissions(updatedApp);
        QVERIFY(writeFile(updatedApp, readFile(updatedApp) + "\nupgrade fixture\n"));
        QVERIFY(QFile::setPermissions(updatedApp, executableMode));
        qint64 maximumExecutable = 0;
        for (const auto &relative : expectedPayloads) {
            if (relative.startsWith(QStringLiteral("bin/")))
                maximumExecutable = qMax(maximumExecutable, QFileInfo(QDir(newer).filePath(relative)).size());
        }
        const qint64 limit = maximumExecutable + 65536;
        const auto oversizedIntegration = QByteArray("{\"padding\":\"")
            + QByteArray(limit + 65536, 'x') + "\"}\n";
        QVERIFY(writeFile(QDir(newer).filePath(expectedPayloads.last()), oversizedIntegration));
        const auto attempted = run(m_manager, {QStringLiteral("install"), QStringLiteral("--from"), newer,
            QStringLiteral("--prefix"), area.options.prefix, QStringLiteral("--data-home"), area.options.dataHome,
            QStringLiteral("--config-home"), area.options.configHome},
            isolatedEnvironment(area.root.path(), area.options.dataHome), 15000, limit);
        QVERIFY2(attempted.started && attempted.finished && attempted.status == QProcess::NormalExit
            && attempted.code != 0, attempted.output.constData());
        QVERIFY2(attempted.output.contains("rolled back"), attempted.output.constData());
        verifyInstalled(area.options, m_stage);
        QCOMPARE(readFile(InstallManager::manifestPath(area.options.prefix)), manifestBefore);
        QCOMPARE(readFile(InstallManager::launcherPath(area.options.configHome)), launcherBefore);
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void autostartRoundTripsNativePathsThroughGio_data()
    {
        QTest::addColumn<QString>("suffix");
        QTest::newRow("spaces") << QStringLiteral("prefix with spaces");
        QTest::newRow("unicode") << QString::fromUtf8("δοκιμή Ω 中文");
        QTest::newRow("percent-and-equals") << QStringLiteral("prefix%value=one");
        QTest::newRow("reserved-characters") << QStringLiteral("prefix'quote\" dollar$ back`slash\\ amp&semi;");
    }
    void autostartRoundTripsNativePathsThroughGio()
    {
        QFETCH(QString, suffix);
        CaseDirectory area; QVERIFY(area.root.isValid());
        area.options.prefix = QDir(area.root.path()).filePath(suffix);
        area.options.dataHome = QDir(area.root.path()).filePath(QStringLiteral("menu data Ω %="));
        area.options.configHome = QDir(area.root.path()).filePath(QStringLiteral("session config Ω %="));
        const QString source = QDir(area.root.path()).filePath(QStringLiteral("launcher-fixture-stage"));
        QVERIFY(copyTree(m_stage, source));
        const QString launcherPayload = QStringLiteral("bin/desktop-monitor-manage");
        const QString fixture = QDir(source).filePath(launcherPayload);
        QVERIFY(QFile::remove(fixture));
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), fixture));
        QVERIFY(QFile::setPermissions(fixture, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        const auto installed = InstallManager::install(source, area.options);
        QVERIFY2(installed.ok, qPrintable(installed.message));
        const QString marker = QDir(area.root.path()).filePath(QStringLiteral("observed-launch.json"));
        auto environment = isolatedEnvironment(area.root.path(), area.options.dataHome);
        environment.insert(QStringLiteral("DM_INSTALL_TEST_MARKER"), QStringLiteral("1"));
        environment.insert(QStringLiteral("DM_INSTALL_TEST_RESULT"), marker);
        const auto launched = run(m_gio, {QStringLiteral("launch"), InstallManager::launcherPath(area.options.configHome)}, environment);
        QVERIFY2(launched.started && launched.finished && launched.code == 0, launched.output.constData());
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(marker), 5000);
        const auto observed = QJsonDocument::fromJson(readFile(marker)).object();
        QCOMPARE(observed.value(QStringLiteral("cwd")).toString(), QDir(area.options.prefix).filePath(QStringLiteral("bin")));
        QCOMPARE(observed.value(QStringLiteral("program")).toString(), area.path(launcherPayload));
        QCOMPARE(observed.value(QStringLiteral("argc")).toInt(), 2);
        QCOMPARE(observed.value(QStringLiteral("argument")).toString(), QStringLiteral("session-start"));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void installedAppAndUninstallerWorkWithoutTheStagedSource()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        const QString disposableSource = QDir(area.root.path()).filePath(QStringLiteral("disposable-stage"));
        QVERIFY(copyTree(m_stage, disposableSource));
        const auto installed = run(m_manager, {QStringLiteral("install"), QStringLiteral("--from"), disposableSource,
            QStringLiteral("--prefix"), area.options.prefix, QStringLiteral("--data-home"), area.options.dataHome,
            QStringLiteral("--config-home"), area.options.configHome});
        QVERIFY2(installed.started && installed.finished && installed.code == 0, installed.output.constData());
        QVERIFY(QDir(disposableSource).removeRecursively());
        auto environment = isolatedEnvironment(area.root.path(), area.options.dataHome);
        environment.remove(QStringLiteral("QT_QPA_PLATFORM"));
        const auto version = run(area.path(expectedPayloads.first()), {QStringLiteral("--version")}, environment);
        QVERIFY2(version.started && version.finished && version.status == QProcess::NormalExit
            && version.code == 0 && version.output.contains("2.0.0"), version.output.constData());
        const auto smoke = run(area.path(expectedPayloads.first()), {QStringLiteral("--self-test")}, environment, 15000);
        QVERIFY2(smoke.started && smoke.finished && smoke.status == QProcess::NormalExit && smoke.code == 0, smoke.output.constData());
        QVERIFY(smoke.output.contains("Installation self-test passed"));
        QVERIFY(!smoke.output.contains("Installation self-test failed"));
        const QString installedManager = area.path(QStringLiteral("bin/desktop-monitor-manage"));
        // A changed XDG preference must not redirect uninstall to a different
        // menu directory. Supply the original override to finish removal.
        environment.insert(QStringLiteral("XDG_DATA_HOME"), QDir(area.root.path()).filePath(QStringLiteral("changed-data-home")));
        const auto drifted = run(installedManager, {QStringLiteral("uninstall"), QStringLiteral("--files-only")}, environment);
        QVERIFY2(drifted.started && drifted.finished && drifted.status == QProcess::NormalExit
            && drifted.code != 0, drifted.output.constData());
        verifyInstalled(area.options, m_stage);
        const auto removed = run(installedManager, {QStringLiteral("uninstall"), QStringLiteral("--files-only"), QStringLiteral("--data-home"), area.options.dataHome,
            QStringLiteral("--config-home"), area.options.configHome}, environment);
        QVERIFY2(removed.started && removed.finished && removed.code == 0, removed.output.constData());
        QVERIFY(!QFileInfo::exists(InstallManager::manifestPath(area.options.prefix)));
        QVERIFY(!QFileInfo::exists(InstallManager::launcherPath(area.options.configHome)));
        for (const auto &relative : expectedPayloads) QVERIFY(!QFileInfo::exists(area.path(relative)));
    }

    void installedFontLicenseIsCompleteAndAvailableWithoutADesktop()
    {
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString licensePath = QFINDTESTDATA("../qml/fonts/OFL.txt");
        QVERIFY2(!licensePath.isEmpty(), "The bundled font's complete license must be available to verification.");
        const QByteArray expectedLicense = readFile(licensePath);
        QVERIFY(expectedLicense.contains("SIL OPEN FONT LICENSE"));
        QVERIFY(expectedLicense.contains("Version 1.1"));
        QVERIFY(expectedLicense.contains("JetBrains"));
        auto environment = isolatedEnvironment(area.root.path(), area.options.dataHome);
        environment.remove(QStringLiteral("QT_QPA_PLATFORM"));
        environment.remove(QStringLiteral("QT_QUICK_BACKEND"));
        const auto printed = run(area.path(expectedPayloads.first()), {QStringLiteral("--font-license")}, environment, 5000);
        QVERIFY2(printed.started && printed.finished && printed.status == QProcess::NormalExit
            && printed.code == 0, printed.output.constData());
        QCOMPARE(printed.output.trimmed(), expectedLicense.trimmed());
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }

    void installationDiagnosticRejectsBrokenCompanions_data()
    {
        QTest::addColumn<QString>("fault");
        QTest::newRow("missing") << QStringLiteral("missing");
        QTest::newRow("malformed-output") << QStringLiteral("malformed");
        QTest::newRow("hung-process") << QStringLiteral("hang");
    }
    void installationDiagnosticRejectsBrokenCompanions()
    {
        QFETCH(QString, fault);
        CaseDirectory area; QVERIFY(area.root.isValid());
        QVERIFY(InstallManager::install(m_stage, area.options).ok);
        const QString helper = area.path(QStringLiteral("bin/desktop-monitor-storage-probe"));
        const auto original = readFile(helper);
        const auto permissions = QFile::permissions(helper);
        QVERIFY(QFile::remove(helper));
        if (fault != QStringLiteral("missing")) {
            QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), helper));
            QVERIFY(QFile::setPermissions(helper, permissions));
        }
        auto environment = isolatedEnvironment(area.root.path(), area.options.dataHome);
        environment.remove(QStringLiteral("QT_QPA_PLATFORM"));
        environment.insert(QStringLiteral("DM_INSTALL_TEST_PROBE"), fault);
        const auto checked = run(area.path(expectedPayloads.first()), {QStringLiteral("--self-test")}, environment, 10000);
        QVERIFY2(checked.started && checked.finished && checked.status == QProcess::NormalExit
            && checked.code != 0, checked.output.constData());
        QVERIFY2(checked.output.contains("Installation self-test failed"), checked.output.constData());
        QVERIFY(!checked.output.contains("Installation self-test passed"));
        if (fault == QStringLiteral("missing")) QVERIFY(checked.output.contains("could not start"));
        if (fault == QStringLiteral("hang")) QVERIFY(checked.output.contains("timed out"));
        QVERIFY(writeFile(helper, original));
        QVERIFY(QFile::setPermissions(helper, permissions));
        QVERIFY(InstallManager::uninstall(area.options).ok);
    }
};

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    const QString probeMode = qEnvironmentVariable("DM_INSTALL_TEST_PROBE");
    if (!probeMode.isEmpty()
        && QFileInfo(QCoreApplication::applicationFilePath()).fileName() == QStringLiteral("desktop-monitor-storage-probe")) {
        if (probeMode == QStringLiteral("hang")) return app.exec();
        QTextStream(stdout) << "malformed protocol output" << Qt::endl;
        return 0;
    }
    if (qEnvironmentVariable("DM_INSTALL_TEST_MARKER") == QStringLiteral("1")
        && QFileInfo(QCoreApplication::applicationFilePath()).fileName() == QStringLiteral("desktop-monitor-manage")) {
        const QString resultPath = qEnvironmentVariable("DM_INSTALL_TEST_RESULT");
        if (!QDir::isAbsolutePath(resultPath)) return 91;
        QJsonObject result{{QStringLiteral("cwd"), QDir::currentPath()},
                           {QStringLiteral("program"), QCoreApplication::applicationFilePath()},
                           {QStringLiteral("argc"), argc},
                           {QStringLiteral("argument"), argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString()}};
        return writeFile(resultPath, QJsonDocument(result).toJson(QJsonDocument::Compact)) ? 0 : 92;
    }
    InstallTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "install.moc"
