#include "PlasmaActivation.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTextStream>
#include <QSettings>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>

#include <functional>
#include <csignal>
#include <sys/resource.h>

namespace {
QByteArray read(const QString &path)
{
    QFile file(path); return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
bool write(const QString &path, const QByteArray &data, bool executable = false)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) return false;
    auto mode = QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther;
    if (executable) mode |= QFile::ExeOwner | QFile::ExeGroup | QFile::ExeOther;
    return QFile::setPermissions(path, mode);
}
QString argument(const QStringList &arguments, const QString &name)
{
    const int position = arguments.indexOf(name);
    return position >= 0 && position + 1 < arguments.size() ? arguments[position + 1] : QString();
}
QString settingsKey(const QStringList &arguments)
{
    return argument(arguments, "--file") + QLatin1Char('\n') + argument(arguments, "--group")
        + QLatin1Char('\n') + argument(arguments, "--key");
}
struct Call { QString program; QStringList arguments; };

struct Fixture {
    QTemporaryDir root{QCoreApplication::applicationDirPath() + QStringLiteral("/plasma-activation-XXXXXX")};
    InstallManager::Options options;
    QString stockData, stockShell, sourceLayout, targetLayout, metadata;
    QHash<QString,QString> keys;
    QList<Call> calls;
    QString serviceState = QStringLiteral("active");
    QString serviceResult = QStringLiteral("success");
    int waits = 0;
    QStringList checkedServiceStates;
    bool sessionSupported = true;
    QStringList locations;
    std::function<bool(const Call &)> failCommand;
    std::function<bool(int)> failWait;
    std::function<void()> afterStop;
    QString setupError;

    bool setup(const QString &suffix = QStringLiteral("ordinary-user")) {
        if (!root.isValid()) return false;
        options = {root.filePath(suffix + "/prefix"), root.filePath(suffix + "/data"), root.filePath(suffix + "/config")};
        const QString stage = root.filePath("stage");
        for (const auto &relative : InstallManager::payloadPaths()) {
            QByteArray bytes = "isolated executable/package fixture\n";
            if (relative.startsWith("share/plasma/")) {
                bytes = read(QDir(QStringLiteral(MONITOR_SOURCE_DIR)).filePath("integrations/" + relative.mid(6)));
                if (bytes.isEmpty()) { setupError = "Cannot read source package: " + relative; return false; }
            }
            if (!write(QDir(stage).filePath(relative), bytes, relative.startsWith("bin/"))) return false;
        }
        const auto installed = InstallManager::install(stage, options);
        if (!installed.ok) { setupError = installed.message; return false; }
        stockData = root.filePath("system-data");
        stockShell = QDir(stockData).filePath("plasma/shells/org.kde.plasma.desktop");
        const QJsonObject stock{{"KPackageStructure","Plasma/Shell"},
            {"KPlugin",QJsonObject{{"Id","org.kde.plasma.desktop"},{"Name","Fixture stock shell"}}}};
        if (!write(QDir(stockShell).filePath("metadata.json"), QJsonDocument(stock).toJson())) return false;
        for (const QString &path : {QStringLiteral("contents/views/Panel.qml"), QStringLiteral("contents/views/Desktop.qml"),
                                  QStringLiteral("contents/configuration/PanelConfiguration.qml")})
            if (!write(QDir(stockShell).filePath(path), "// Fixture stock shell, not a user override\n")) return false;
        locations = {options.dataHome, stockData};
        sourceLayout = QDir(options.configHome).filePath("plasma-org.kde.plasma.desktop-appletsrc");
        targetLayout = QDir(options.configHome).filePath("plasma-" + PlasmaActivation::shellPackageId() + "-appletsrc");
        metadata = QDir(options.dataHome).filePath("plasma/shells/" + PlasmaActivation::shellPackageId() + "/metadata.json");
        if (!write(sourceLayout, "[Containments][2]\nplugin=org.kde.panel\n[Containments][2][Applets][5][Configuration][General]\nlaunchers=applications:fixture.desktop\n")) return false;
        return true;
    }
    PlasmaActivation::Runtime runtime() {
        PlasmaActivation::Runtime result;
        result.checkSession = [this](const InstallManager::Options &actual) {
            checkedServiceStates.append(serviceState);
            if (actual.prefix != options.prefix || actual.dataHome != options.dataHome || actual.configHome != options.configHome)
                return InstallManager::Result{false, "Unexpected per-user roots"};
            return InstallManager::Result{sessionSupported, sessionSupported ? "Isolated KDE session" : "Unsupported fixture GNOME session"};
        };
        result.dataLocations = [this] { return locations; };
        result.waitForShell = [this] {
            ++waits;
            return InstallManager::Result{serviceState=="active" && !(failWait && failWait(waits)), "Injected shell readiness result"};
        };
        result.run = [this](const QString &program, const QStringList &arguments) {
            const Call call{program, arguments}; calls.append(call);
            if (failCommand && failCommand(call)) return PlasmaActivation::CommandResult{false, {}, "Injected native command failure"};
            if (program == "kreadconfig6") {
                const auto key = settingsKey(arguments);
                return PlasmaActivation::CommandResult{true,
                    (keys.contains(key) ? keys.value(key) : argument(arguments,"--default")).toUtf8() + '\n', {}};
            }
            if (program == "kwriteconfig6") {
                const auto key = settingsKey(arguments);
                if (arguments.contains("--delete")) keys.remove(key); else keys.insert(key, arguments.last());
                return PlasmaActivation::CommandResult{true, {}, {}};
            }
            if (program == "plasma-apply-desktoptheme") {
                const auto key = QDir(options.configHome).filePath("plasmarc") + "\nTheme\nname";
                keys.insert(key, arguments.value(0));
                return PlasmaActivation::CommandResult{true, {}, {}};
            }
            if (program == "systemctl") {
                if (arguments.last()!="plasma-plasmashell.service") return PlasmaActivation::CommandResult{false,{},"Refused unrelated fixture unit"};
                if (arguments.contains("show")) return PlasmaActivation::CommandResult{true,
                    (arguments.contains("--property=Result")?serviceResult:serviceState).toUtf8() + '\n', {}};
                if (arguments.contains("stop")) {
                    if (serviceState!="failed") serviceState = "inactive";
                    if (afterStop) afterStop(); return PlasmaActivation::CommandResult{true, {}, {}};
                }
                if (arguments.contains("reset-failed")) { serviceState="inactive"; serviceResult="success"; return PlasmaActivation::CommandResult{true,{}, {}}; }
                if (arguments.contains("start")) {
                    if (serviceResult=="start-limit-hit") { serviceState="failed"; return PlasmaActivation::CommandResult{false,{},"Fixture start rate limit"}; }
                    serviceState = "active"; serviceResult="success"; return PlasmaActivation::CommandResult{true, {}, {}};
                }
            }
            return PlasmaActivation::CommandResult{false, {}, "Unexpected native tool in fixture: " + program};
        };
        return result;
    }
    int mutations() const {
        int count = 0;
        for (const auto &call : calls)
            if (call.program != "kreadconfig6" && !(call.program == "systemctl" && call.arguments.contains("show"))) ++count;
        return count;
    }
    int stops() const { int count=0; for (const auto &call:calls) if (call.program=="systemctl" && call.arguments.contains("stop")) ++count; return count; }
    int starts() const { int count=0; for (const auto &call:calls) if (call.program=="systemctl" && call.arguments.contains("start")) ++count; return count; }
    int resets() const { int count=0; for (const auto &call:calls) if (call.program=="systemctl" && call.arguments.contains("reset-failed")) ++count; return count; }
    bool selected(const QString &value) const { return keys.values().contains(value); }
};
}

class PlasmaActivationTest final : public QObject
{
    Q_OBJECT
private slots:
    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }
    void activationUsesIsolatedUserRootsAndStockFallback_data() {
        QTest::addColumn<QString>("suffix");
        QTest::newRow("ordinary-user") << QStringLiteral("another-account");
        QTest::newRow("unicode-spaces-literal-punctuation") << QStringLiteral("User Ω space % '$=\\");
    }
    void activationUsesIsolatedUserRootsAndStockFallback() {
        QFETCH(QString,suffix); Fixture fixture; QVERIFY2(fixture.setup(suffix),qPrintable(fixture.setupError));
        const auto original = read(fixture.sourceLayout);
        const auto result = PlasmaActivation::activate(fixture.options, fixture.runtime()); QVERIFY2(result.ok,qPrintable(result.message));
        QVERIFY(fixture.selected(PlasmaActivation::shellPackageId()));
        QVERIFY(fixture.selected(InstallManager::plasmaThemeId()));
        QCOMPARE(read(fixture.sourceLayout), original); QCOMPARE(read(fixture.targetLayout), original);
        const auto sharedMode=QFile::ReadGroup|QFile::WriteGroup|QFile::ExeGroup|QFile::ReadOther|QFile::WriteOther|QFile::ExeOther;
        QVERIFY(!(QFile::permissions(fixture.targetLayout)&sharedMode));
        const auto wrapper=QJsonDocument::fromJson(read(fixture.metadata)).object();
        QCOMPARE(wrapper.value("KPackageStructure").toString(),QStringLiteral("Plasma/Shell"));
        QCOMPARE(wrapper.value("KPlugin").toObject().value("Id").toString(),PlasmaActivation::shellPackageId());
        QVERIFY(read(fixture.metadata).contains(fixture.stockShell.toUtf8()));
        QVERIFY(!QFileInfo::exists(QFileInfo(fixture.metadata).absolutePath()+"/contents/views/Panel.qml"));
        QVERIFY(QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
        QCOMPARE(fixture.serviceState,QStringLiteral("active")); QCOMPARE(fixture.stops(),1); QCOMPARE(fixture.starts(),1); QCOMPARE(fixture.resets(),0);
        QVERIFY(PlasmaActivation::status(fixture.options,fixture.runtime()).ok);
    }
    void unsupportedSessionDoesNotChangeSettingsOrCreateArtifacts() {
        Fixture fixture; QVERIFY(fixture.setup()); fixture.sessionSupported=false;
        const auto before=read(fixture.sourceLayout);
        QVERIFY(!PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.mutations(),0); QCOMPARE(read(fixture.sourceLayout),before);
        QVERIFY(!QFileInfo::exists(fixture.metadata)); QVERIFY(!QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
    }
    void actualUnsupportedDesktopGuardRunsWithoutMockBypass() {
        Fixture fixture; QVERIFY(fixture.setup());
        const auto source=read(fixture.sourceLayout);
        QProcess process;
        auto environment=QProcessEnvironment::systemEnvironment();
        environment.insert("XDG_CURRENT_DESKTOP","ubuntu:GNOME");
        environment.insert("XDG_DATA_HOME",fixture.options.dataHome);
        environment.insert("XDG_CONFIG_HOME",fixture.options.configHome);
        process.setProcessEnvironment(environment);
        process.start(QCoreApplication::applicationFilePath(),{"--native-unsupported-fixture",fixture.options.prefix,
            fixture.options.dataHome,fixture.options.configHome});
        QVERIFY(process.waitForStarted(1500)); QVERIFY(process.waitForFinished(3000));
        QCOMPARE(process.exitStatus(),QProcess::NormalExit); QCOMPARE(process.exitCode(),0);
        const auto answer=QJsonDocument::fromJson(process.readAllStandardOutput()).object();
        QVERIFY(answer.value("rejected").toBool());
        QVERIFY(answer.value("reason").toString().contains("Plasma 6 session"));
        QCOMPARE(read(fixture.sourceLayout),source);
        QVERIFY(!QFileInfo::exists(fixture.metadata));
        QVERIFY(!QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
    }
    void userShellOverrideCannotBeChosenAsStockFallback() {
        Fixture fixture; QVERIFY(fixture.setup());
        const QString userStock=QDir(fixture.options.dataHome).filePath("plasma/shells/org.kde.plasma.desktop");
        for (const QString &relative:{QStringLiteral("metadata.json"),QStringLiteral("contents/views/Panel.qml"),
            QStringLiteral("contents/views/Desktop.qml"),QStringLiteral("contents/configuration/PanelConfiguration.qml")})
            QVERIFY(write(QDir(userStock).filePath(relative),read(QDir(fixture.stockShell).filePath(relative))));
        fixture.locations={fixture.options.dataHome};
        QVERIFY(!PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.mutations(),0); QVERIFY(!QFileInfo::exists(fixture.metadata));
    }
    void modifiedInstallationOrForeignArtifactsArePreserved_data() {
        QTest::addColumn<QString>("kind");
        for (const char *kind:{"payload","wrapper","receipt","wrapper-symlink","wrapper-directory"}) QTest::newRow(kind)<<QString::fromLatin1(kind);
    }
    void modifiedInstallationOrForeignArtifactsArePreserved() {
        QFETCH(QString,kind); Fixture fixture; QVERIFY(fixture.setup());
        QString target=kind=="payload"?QDir(fixture.options.prefix).filePath(InstallManager::plasmaPayloadPaths().first()):
            kind=="receipt"?PlasmaActivation::receiptPath(fixture.options.prefix):fixture.metadata;
        if (kind=="wrapper-symlink") {
            const QString outside=fixture.root.filePath("foreign.json"); QVERIFY(write(outside,"foreign file\n"));
            QVERIFY(QDir().mkpath(QFileInfo(target).absolutePath())); QVERIFY(QFile::link(outside,target));
        } else if (kind=="wrapper-directory") {
            QVERIFY(write(QFileInfo(target).absolutePath()+"/user-note.txt","unowned shell directory contents\n"));
        } else QVERIFY(write(target,"foreign or modified contents\n"));
        const auto before=read(target);
        QVERIFY(!PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QCOMPARE(read(target),before); QCOMPARE(fixture.mutations(),0);
        if (kind=="wrapper-directory") QCOMPARE(read(QFileInfo(target).absolutePath()+"/user-note.txt"),QByteArray("unowned shell directory contents\n"));
    }
    void cloneHappensAfterStopAndExistingV2LayoutIsNeverOverwritten() {
        Fixture fixture; QVERIFY(fixture.setup());
        fixture.afterStop=[&] { QVERIFY(write(fixture.sourceLayout,"latest layout saved while stopping\n")); };
        QVERIFY(PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QCOMPARE(read(fixture.targetLayout),QByteArray("latest layout saved while stopping\n"));
        QVERIFY(write(fixture.targetLayout,"user edited v2 layout and pinned applications\n"));
        const int stops=fixture.stops(),starts=fixture.starts();
        QVERIFY(PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.stops(),stops); QCOMPARE(fixture.starts(),starts);
        QCOMPARE(read(fixture.targetLayout),QByteArray("user edited v2 layout and pinned applications\n"));
    }
    void appliedReceiptCannotClaimAnInactiveShellIsAlreadyActive() {
        Fixture fixture; QVERIFY(fixture.setup());
        QVERIFY(PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        const auto receipt=read(PlasmaActivation::receiptPath(fixture.options.prefix));
        const auto metadata=read(fixture.metadata); const auto selected=fixture.keys;
        fixture.serviceState="inactive";
        QVERIFY(!PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.keys,selected); QCOMPARE(read(fixture.metadata),metadata);
        QCOMPARE(read(PlasmaActivation::receiptPath(fixture.options.prefix)),receipt);
    }
    void oversizedCombinedBackupsAreRefusedBeforeAnyMutation() {
        Fixture fixture; QVERIFY(fixture.setup());
        const QByteArray large(7*1024*1024,'#');
        const QString shellConfig=QDir(fixture.options.configHome).filePath("plasmashellrc");
        const QString themeConfig=QDir(fixture.options.configHome).filePath("plasmarc");
        QVERIFY(write(shellConfig,large)); QVERIFY(write(themeConfig,large));
        QVERIFY(!PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.mutations(),0); QCOMPARE(read(shellConfig),large); QCOMPARE(read(themeConfig),large);
        QVERIFY(!QFileInfo::exists(fixture.metadata));
        QVERIFY(!QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
    }
    void failedNativeOperationRollsBackOwnedSettings_data() {
        QTest::addColumn<QString>("kind");
        for (const char *kind:{"read","style","stop","start","readiness"}) QTest::newRow(kind)<<QString::fromLatin1(kind);
    }
    void failedNativeOperationRollsBackOwnedSettings() {
        QFETCH(QString,kind); Fixture fixture; QVERIFY(fixture.setup());
        bool failed=false;
        fixture.failCommand=[&](const Call &call) {
            const bool match=(kind=="read" && call.program=="kreadconfig6") || (kind=="style" && call.program=="plasma-apply-desktoptheme")
                || (call.program=="systemctl" && call.arguments.contains(kind));
            if (!failed && match) { failed=true; return true; } return false;
        };
        fixture.failWait=[&](int attempt) { Q_UNUSED(attempt); return kind=="readiness" && fixture.starts()==1; };
        const auto keys=fixture.keys; const auto original=read(fixture.sourceLayout);
        QVERIFY(!PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.keys,keys); QCOMPARE(read(fixture.sourceLayout),original);
        QCOMPARE(fixture.serviceState,QStringLiteral("active"));
        QVERIFY(!QFileInfo::exists(fixture.metadata)); QVERIFY(!QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
    }
    void failedAppliedReceiptWriteRollsBackWithoutAFalseSuccess() {
        Fixture fixture; QVERIFY(fixture.setup());
        struct WriteLimit {
            rlimit saved{}; bool enabled=false;
            using Handler = void (*)(int);
            Handler handler=SIG_DFL;
            bool enable() {
                if (enabled) return true;
                if (getrlimit(RLIMIT_FSIZE,&saved)!=0) return false;
                handler=std::signal(SIGXFSZ,SIG_IGN);
                const rlimit blocked{0,saved.rlim_max};
                enabled=setrlimit(RLIMIT_FSIZE,&blocked)==0;
                if (!enabled) std::signal(SIGXFSZ,handler);
                return enabled;
            }
            void restore() { if (enabled) { setrlimit(RLIMIT_FSIZE,&saved); enabled=false; std::signal(SIGXFSZ,handler); } }
            ~WriteLimit() { restore(); }
        } limit;
        bool triggered=false;
        fixture.failCommand=[&](const Call &call) {
            if (call.program=="kwriteconfig6" && call.arguments.last()==PlasmaActivation::shellPackageId())
                triggered=limit.enable();
            return false;
        };
        const auto original=fixture.keys;
        const auto result=PlasmaActivation::activate(fixture.options,fixture.runtime());
        limit.restore();
        QVERIFY2(triggered,"The fixture must block actual writes only after activation changed its owned shell key");
        QVERIFY(!result.ok); QCOMPARE(fixture.keys,original);
        QCOMPARE(fixture.serviceState,QStringLiteral("active"));
        QVERIFY(!QFileInfo::exists(fixture.metadata));
        QVERIFY(!QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
    }
    void failedRollbackKeepsRecoveryReceiptAndBlocksUninstall() {
        Fixture fixture; QVERIFY(fixture.setup());
        fixture.failCommand=[](const Call &call) { return call.program=="systemctl" && call.arguments.contains("start"); };
        QVERIFY(!PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QVERIFY(QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
        QVERIFY(!InstallManager::uninstall(fixture.options).ok);
        QCOMPARE(fixture.serviceState,QStringLiteral("inactive"));
        fixture.failCommand={}; fixture.checkedServiceStates.clear();
        const int previousStarts=fixture.starts();
        QVERIFY(PlasmaActivation::revert(fixture.options,fixture.runtime()).ok);
        QVERIFY(fixture.checkedServiceStates.contains(QStringLiteral("inactive")));
        QVERIFY(fixture.starts()>previousStarts);
        QCOMPARE(fixture.serviceState,QStringLiteral("active"));
        QVERIFY(!QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
    }
    void rateLimitedTargetStartupRestoresOriginalKeysBeforeOneRecoveryReset() {
        Fixture fixture; QVERIFY(fixture.setup());
        const auto original=fixture.keys; const auto layout=read(fixture.sourceLayout);
        bool targetFailed=false, resetAfterRestore=false;
        fixture.failCommand=[&](const Call &call) {
            if (call.program=="systemctl" && call.arguments.contains("start") && fixture.selected(PlasmaActivation::shellPackageId())) {
                targetFailed=true; fixture.serviceState="failed"; fixture.serviceResult="start-limit-hit"; return true;
            }
            if (call.program=="systemctl" && call.arguments.contains("reset-failed"))
                resetAfterRestore=fixture.keys==original && fixture.serviceState=="failed";
            return false;
        };
        const auto result=PlasmaActivation::activate(fixture.options,fixture.runtime());
        QVERIFY(!result.ok); QVERIFY(targetFailed); QVERIFY(resetAfterRestore);
        QCOMPARE(fixture.resets(),1); QCOMPARE(fixture.starts(),3);
        QCOMPARE(fixture.keys,original); QCOMPARE(fixture.serviceState,QStringLiteral("active"));
        QCOMPARE(read(fixture.sourceLayout),layout);
        QVERIFY(!QFileInfo::exists(fixture.metadata));
        QVERIFY(!QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
        for (const auto &call:fixture.calls)
            if (call.program=="systemctl") QCOMPARE(call.arguments.last(),QStringLiteral("plasma-plasmashell.service"));
    }
    void genuineServiceFailuresNeverResetOrLoop_data() {
        QTest::addColumn<QString>("reason");
        for (const char *reason:{"exit-code","signal","timeout"}) QTest::newRow(reason)<<QString::fromLatin1(reason);
    }
    void genuineServiceFailuresNeverResetOrLoop() {
        QFETCH(QString,reason); Fixture fixture; QVERIFY(fixture.setup());
        const auto original=fixture.keys;
        fixture.failCommand=[&](const Call &call) {
            if (call.program=="systemctl" && call.arguments.contains("start")) {
                fixture.serviceState="failed"; fixture.serviceResult=reason; return true;
            }
            return false;
        };
        QVERIFY(!PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.keys,original); QCOMPARE(fixture.resets(),0); QCOMPARE(fixture.starts(),2);
        QCOMPARE(fixture.serviceState,QStringLiteral("failed"));
        QVERIFY(QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
        QVERIFY(!InstallManager::uninstall(fixture.options).ok);
    }
    void failedRateLimitRecoveryKeepsReceiptAndHasOneRetryOnly() {
        Fixture fixture; QVERIFY(fixture.setup()); const auto original=fixture.keys;
        fixture.failCommand=[&](const Call &call) {
            if (call.program=="systemctl" && call.arguments.contains("start")) {
                fixture.serviceState="failed"; fixture.serviceResult="start-limit-hit"; return true;
            }
            return false;
        };
        QVERIFY(!PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.keys,original); QCOMPARE(fixture.resets(),1); QCOMPARE(fixture.starts(),3);
        QCOMPARE(fixture.serviceState,QStringLiteral("failed"));
        QVERIFY(QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
        QVERIFY(!InstallManager::uninstall(fixture.options).ok);
        fixture.failCommand={}; const int starts=fixture.starts(),resets=fixture.resets();
        QVERIFY(PlasmaActivation::revert(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.starts()-starts,2); QCOMPARE(fixture.resets()-resets,1);
        QCOMPARE(fixture.serviceState,QStringLiteral("active"));
        QVERIFY(!QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
    }
    void recoveryReadinessFailureDoesNotRestartOrResetAgain() {
        Fixture fixture; QVERIFY(fixture.setup());
        QVERIFY(PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        const int starts=fixture.starts();
        fixture.failWait=[](int) { return true; };
        QVERIFY(!PlasmaActivation::revert(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.starts()-starts,1); QCOMPARE(fixture.resets(),0);
        QVERIFY(!fixture.selected(PlasmaActivation::shellPackageId()));
        QVERIFY(QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
    }
    void revertRestoresOnlyOwnedKeysAndKeepsEditedV2Layout() {
        Fixture fixture; QVERIFY(fixture.setup());
        QVERIFY(PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QVERIFY(write(fixture.targetLayout,"user edited v2 layout\n"));
        QVERIFY(PlasmaActivation::revert(fixture.options,fixture.runtime()).ok);
        QVERIFY(!fixture.selected(PlasmaActivation::shellPackageId())); QVERIFY(!fixture.selected(InstallManager::plasmaThemeId()));
        QCOMPARE(read(fixture.targetLayout),QByteArray("user edited v2 layout\n"));
        QVERIFY(!QFileInfo::exists(fixture.metadata)); QVERIFY(!QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
        QVERIFY(InstallManager::uninstall(fixture.options).ok);
    }
    void revertDoesNotOverwriteSubsequentUserShellOrStyleChoices() {
        Fixture fixture; QVERIFY(fixture.setup());
        QVERIFY(PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        for (auto it=fixture.keys.begin();it!=fixture.keys.end();++it) {
            if (it.value()==PlasmaActivation::shellPackageId()) it.value()="org.example.UserShell";
            if (it.value()==InstallManager::plasmaThemeId()) it.value()="user-selected-style";
        }
        const auto userChoices=fixture.keys;
        QVERIFY(PlasmaActivation::revert(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.keys,userChoices);
    }
    void receiptPresenceFlagsRequireActualBooleans_data() {
        QTest::addColumn<QString>("field");
        QTest::newRow("previous-shell") << QStringLiteral("previousShell");
        QTest::newRow("previous-theme") << QStringLiteral("previousTheme");
    }
    void receiptPresenceFlagsRequireActualBooleans() {
        QFETCH(QString,field); Fixture fixture; QVERIFY(fixture.setup());
        fixture.keys.insert(QDir(fixture.options.configHome).filePath("plasmashellrc")+"\nShell\nShellPackage","org.kde.plasma.desktop");
        fixture.keys.insert(QDir(fixture.options.configHome).filePath("plasmarc")+"\nTheme\nname","user-existing-style");
        QVERIFY(PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        const QString path=PlasmaActivation::receiptPath(fixture.options.prefix);
        auto receipt=QJsonDocument::fromJson(read(path)).object();
        auto key=receipt.value(field).toObject(); key.insert("present","true"); receipt.insert(field,key);
        QVERIFY(write(path,QJsonDocument(receipt).toJson()));
        QVERIFY(QFile::setPermissions(path,QFile::ReadOwner|QFile::WriteOwner));
        const auto before=read(path); const auto selected=fixture.keys; const int mutations=fixture.mutations();
        QVERIFY(!PlasmaActivation::status(fixture.options,fixture.runtime()).ok);
        QVERIFY(!PlasmaActivation::revert(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.keys,selected); QCOMPARE(fixture.mutations(),mutations); QCOMPARE(read(path),before);
    }
    void changedOwnedMetadataPreventsRevertAndRemoval() {
        Fixture fixture; QVERIFY(fixture.setup()); QVERIFY(PlasmaActivation::activate(fixture.options,fixture.runtime()).ok);
        QVERIFY(write(fixture.metadata,"user modified owned metadata\n"));
        const auto selected=fixture.keys;
        QVERIFY(!PlasmaActivation::revert(fixture.options,fixture.runtime()).ok);
        QCOMPARE(fixture.keys,selected); QCOMPARE(read(fixture.metadata),QByteArray("user modified owned metadata\n"));
        QVERIFY(QFileInfo::exists(PlasmaActivation::receiptPath(fixture.options.prefix)));
        QVERIFY(!InstallManager::uninstall(fixture.options).ok);
    }
};
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if (args.size()==5 && args[1]=="--native-unsupported-fixture") {
        const auto result=PlasmaActivation::activate({args[2],args[3],args[4]});
        QTextStream(stdout)<<QJsonDocument(QJsonObject{{"rejected",!result.ok},{"reason",result.message}}).toJson(QJsonDocument::Compact)<<Qt::endl;
        return result.ok?1:0;
    }
    PlasmaActivationTest test;
    return QTest::qExec(&test,argc,argv);
}
#include "plasma_activation.moc"
