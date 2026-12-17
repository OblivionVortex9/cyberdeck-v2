#include "GnomeActivation.h"

#include <QCoreApplication>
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

#include <functional>

namespace {
QByteArray read(const QString &path) { QFile file(path); return file.open(QIODevice::ReadOnly)?file.readAll():QByteArray(); }
bool write(const QString &path,const QByteArray &bytes,QFile::Permissions mode=QFile::ReadOwner|QFile::WriteOwner) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.commit() && QFile::setPermissions(path,mode);
}
struct ScopedDesktop {
    bool present=qEnvironmentVariableIsSet("XDG_CURRENT_DESKTOP"); QByteArray previous=qgetenv("XDG_CURRENT_DESKTOP");
    ScopedDesktop() { qputenv("XDG_CURRENT_DESKTOP","ubuntu:GNOME"); }
    ~ScopedDesktop() { if (present) qputenv("XDG_CURRENT_DESKTOP",previous); else qunsetenv("XDG_CURRENT_DESKTOP"); }
};
QByteArray preference(bool enabled) { return QJsonDocument(QJsonObject{{"schemaVersion",1},{"enabled",enabled}}).toJson(); }
struct Change { QString uuid; bool enabled; };
struct Fixture {
    QTemporaryDir root{QCoreApplication::applicationDirPath()+"/gnome-activation-XXXXXX"};
    InstallManager::Options options;
    GnomeActivation::Snapshot snapshot;
    QList<Change> changes;
    QString error;
    int inspections=0,reloads=0,waits=0;
    bool autoBridge=true,readyActor=true,failReload=false,failInspect=false;
    std::function<bool(const QString&,bool)> failSet;
    std::function<void(int)> onWait;
    std::function<void(QJsonObject&)> alterTaskbar;
    QString uuid=InstallManager::gnomeExtensionId();
    bool setup(const QString &user=QStringLiteral("another-user")) {
        if (!root.isValid()) return false;
        options={root.filePath(user+"/prefix"),root.filePath(user+"/data"),root.filePath(user+"/config")};
        const QString stage=root.filePath("stage");
        for (const QString &relative:InstallManager::payloadPaths()) {
            QByteArray bytes="isolated executable fixture\n";
            QString source;
            if (relative.startsWith("share/plasma/")) source="integrations/"+relative.mid(6);
            if (relative.startsWith("share/gnome-shell/extensions/")) source="integrations/gnome/"+relative.mid(QStringLiteral("share/gnome-shell/extensions/").size());
            if (!source.isEmpty()) { bytes=read(QDir(QStringLiteral(MONITOR_SOURCE_DIR)).filePath(source)); if(bytes.isEmpty()){error="Missing source asset: "+source;return false;} }
            auto mode=QFile::ReadOwner|QFile::WriteOwner|QFile::ReadGroup|QFile::ReadOther;
            if(relative.startsWith("bin/")) mode|=QFile::ExeOwner|QFile::ExeGroup|QFile::ExeOther;
            if(!write(QDir(stage).filePath(relative),bytes,mode))return false;
        }
        { ScopedDesktop desktop; const auto result=InstallManager::install(stage,options);if(!result.ok){error=result.message;return false;} }
        snapshot.supported=true;snapshot.version="48.4";snapshot.userExtensionsEnabled=true;
        snapshot.extensions.insert(uuid,{true,false,true,2,3,InstallManager::gnomeExtensionPath(options.dataHome),{}});
        snapshot.extensions.insert("unrelated@example.invalid",{true,true,true,1,1,root.filePath("unrelated-extension"),{}});
        for(const auto &dock:GnomeActivation::knownDockIds())snapshot.extensions.insert(dock,{});
        return true;
    }
    QString prefs()const{return GnomeActivation::preferencesPath(options.configHome);}
    QString receipt()const{return GnomeActivation::receiptPath(options.prefix);}
    QString retry()const{return GnomeActivation::retryAutostartPath(options.configHome);}
    void refresh() {
        if(!snapshot.extensions.value(uuid).enabled||!autoBridge){snapshot.bridgeAvailable=false;return;}
        snapshot.bridgeAvailable=true;
        const bool enabled=QJsonDocument::fromJson(read(prefs())).object().value("enabled").toBool();
        const QJsonObject reserved{{"monitor",0},{"x",0},{"y",952},{"width",1600},{"height",48}};
        const QJsonObject workarea{{"monitor",0},{"x",0},{"y",32},{"width",1600},{"height",920}};
        snapshot.bridgeStatus={{"schemaVersion",1},{"enabled",true},{"state","running"},{"running",true},
            {"taskbar",QJsonObject{{"apiVersion",1},{"state",enabled&&readyActor?"active":"inactive"},
                {"prefEnabled",enabled},{"enabled",enabled&&readyActor},{"actorCount",enabled&&readyActor?1:0},
                {"reserved",enabled?QJsonValue(reserved):QJsonValue()},{"workarea",enabled?QJsonValue(workarea):QJsonValue()},
                {"ownedDockUUIDs",QJsonArray()},{"error",""}}}};
        if(alterTaskbar){auto taskbar=snapshot.bridgeStatus.value("taskbar").toObject();alterTaskbar(taskbar);snapshot.bridgeStatus.insert("taskbar",taskbar);}
    }
    GnomeActivation::Runtime runtime() {
        GnomeActivation::Runtime r;
        r.inspect=[this](const InstallManager::Options &actual,GnomeActivation::Snapshot *out){
            ++inspections;
            if(failInspect)return InstallManager::Result{false,"Injected session inspection failure"};
            if(actual.prefix!=options.prefix||actual.dataHome!=options.dataHome||actual.configHome!=options.configHome)return InstallManager::Result{false,"Unexpected current-user roots"};
            *out=snapshot;return InstallManager::Result{true,{}};
        };
        r.setEnabled=[this](const QString &target,bool enabled){
            changes.append({target,enabled});
            if(failSet&&failSet(target,enabled))return InstallManager::Result{false,"Injected extension operation failure"};
            auto info=snapshot.extensions.value(target);
            if(!info.found||!info.canChange)return InstallManager::Result{false,"Fixture extension cannot change"};
            info.enabled=enabled;info.state=enabled?1:2;snapshot.extensions.insert(target,info);
            if(target==uuid)refresh();
            return InstallManager::Result{true,{}};
        };
        r.reloadTaskbar=[this]{++reloads;if(failReload)return InstallManager::Result{false,"Injected actor reload failure"};refresh();return InstallManager::Result{true,{}};};
        r.wait=[this](int milliseconds){++waits;if(onWait)onWait(milliseconds);};
        return r;
    }
    int ownChanges(bool enabled)const{int n=0;for(const auto &change:changes)if(change.uuid==uuid&&change.enabled==enabled)++n;return n;}
};
}

class GnomeActivationTest final:public QObject {
    Q_OBJECT
private slots:
    void init(){QTest::failOnWarning(QRegularExpression(QStringLiteral(".*")));}

    void bridgeOnlyActivationOwnsEnableWithoutChangingPreferencesOrDocks(){
        Fixture f;QVERIFY(f.setup());
        const auto dock=GnomeActivation::knownDockIds().first();
        f.snapshot.extensions[dock]={true,true,true,1,1,f.root.filePath("native-dock"),{}};
        const auto result=GnomeActivation::activateBridgeOnly(f.options,f.runtime());
        QVERIFY2(result.ok,qPrintable(result.message));
        QVERIFY(!QFileInfo::exists(f.prefs()));QCOMPARE(f.reloads,0);
        QVERIFY(f.snapshot.extensions.value(f.uuid).enabled);QCOMPARE(f.ownChanges(true),1);
        QVERIFY(f.snapshot.extensions.value(dock).enabled);
        for(const auto &change:f.changes)QCOMPARE(change.uuid,f.uuid);
        const auto receipt=QJsonDocument::fromJson(read(f.receipt())).object();
        QCOMPARE(receipt.value("schemaVersion").toInt(),2);QVERIFY(receipt.value("bridgeOnly").toBool());
        QVERIFY(!InstallManager::uninstall(f.options).ok);
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
        QVERIFY(!f.snapshot.extensions.value(f.uuid).enabled);QCOMPARE(f.ownChanges(false),1);
        QVERIFY(f.snapshot.extensions.value(dock).enabled);QVERIFY(!QFileInfo::exists(f.prefs()));
        QVERIFY(!QFileInfo::exists(f.receipt()));QCOMPARE(f.reloads,0);
    }
    void bridgeOnlyPreservesPriorEnabledChoiceAndLaterPreferenceBytes(){
        Fixture f;QVERIFY(f.setup());const auto original=preference(false);QVERIFY(write(f.prefs(),original));
        f.snapshot.extensions[f.uuid].enabled=true;f.snapshot.extensions[f.uuid].state=1;f.refresh();
        QVERIFY(GnomeActivation::activateBridgeOnly(f.options,f.runtime()).ok);
        QCOMPARE(read(f.prefs()),original);QCOMPARE(f.ownChanges(true),0);QCOMPARE(f.reloads,0);
        const QByteArray later="later user preference bytes\n";QVERIFY(write(f.prefs(),later));
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
        QCOMPARE(read(f.prefs()),later);QVERIFY(f.snapshot.extensions.value(f.uuid).enabled);
        QCOMPARE(f.ownChanges(false),0);QCOMPARE(f.reloads,0);
    }
    void bridgeOnlyPendingRetryDoesNotEnableTheTaskbarAfterLogin(){
        Fixture f;QVERIFY(f.setup());f.snapshot.extensions[f.uuid].found=false;
        const auto pending=GnomeActivation::activateBridgeOnly(f.options,f.runtime());
        QVERIFY2(pending.ok,qPrintable(pending.message));
        QVERIFY(pending.message.contains("pending-login"));QVERIFY(!QFileInfo::exists(f.prefs()));
        QVERIFY(read(f.retry()).contains("activate-gnome-bridge --prefix"));QVERIFY(f.changes.isEmpty());
        f.snapshot.extensions[f.uuid].found=true;f.snapshot.extensions[f.uuid].version=3;
        QVERIFY(GnomeActivation::activateBridgeOnly(f.options,f.runtime()).ok);
        QVERIFY(!QFileInfo::exists(f.prefs()));QVERIFY(!QFileInfo::exists(f.retry()));QCOMPARE(f.reloads,0);
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
        QVERIFY(!f.snapshot.extensions.value(f.uuid).enabled);
    }
    void explicitTaskbarActivationCanPromoteBridgeOwnershipAndRestoreTheOriginalChoices(){
        Fixture f;QVERIFY(f.setup());const auto original=preference(false);QVERIFY(write(f.prefs(),original));
        QVERIFY(GnomeActivation::activateBridgeOnly(f.options,f.runtime()).ok);
        QCOMPARE(read(f.prefs()),original);QCOMPARE(f.ownChanges(true),1);
        QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);
        QVERIFY(QJsonDocument::fromJson(read(f.prefs())).object().value("enabled").toBool());
        QVERIFY(!QJsonDocument::fromJson(read(f.receipt())).object().value("bridgeOnly").toBool());
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
        QCOMPARE(read(f.prefs()),original);QVERIFY(!f.snapshot.extensions.value(f.uuid).enabled);
        QCOMPARE(f.ownChanges(true),1);QCOMPARE(f.ownChanges(false),1);
    }
    void pendingBridgeRetryCanBePromotedWithoutLeavingAnInvalidRetryHash(){
        Fixture f;QVERIFY(f.setup());f.snapshot.extensions[f.uuid].found=false;
        QVERIFY(GnomeActivation::activateBridgeOnly(f.options,f.runtime()).ok);
        QVERIFY(read(f.retry()).contains("activate-gnome-bridge"));
        f.snapshot.extensions[f.uuid].found=true;f.snapshot.extensions[f.uuid].version=3;
        const auto activated=GnomeActivation::activate(f.options,f.runtime());
        QVERIFY2(activated.ok,qPrintable(activated.message));
        QVERIFY(!QFileInfo::exists(f.retry()));
        QVERIFY(!QJsonDocument::fromJson(read(f.receipt())).object().value("bridgeOnly").toBool());
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
        QVERIFY(!QFileInfo::exists(f.prefs()));QVERIFY(!f.snapshot.extensions.value(f.uuid).enabled);
    }
    void bridgeStartupDoesNotDowngradeAnExistingTaskbarReceipt(){
        Fixture f;QVERIFY(f.setup());QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);
        const auto prefs=read(f.prefs()),receipt=read(f.receipt());const int reloads=f.reloads;
        QVERIFY(GnomeActivation::activateBridgeOnly(f.options,f.runtime()).ok);
        QCOMPARE(read(f.prefs()),prefs);QCOMPARE(read(f.receipt()),receipt);QCOMPARE(f.reloads,reloads);
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
    }
    void legacyFullReceiptIsStillRestorableAndPreparedBridgeReceiptDoesNotAutoRetry(){
        Fixture f;QVERIFY(f.setup());QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);
        auto receipt=QJsonDocument::fromJson(read(f.receipt())).object();
        receipt.insert("schemaVersion",1);receipt.remove("bridgeOnly");QVERIFY(write(f.receipt(),QJsonDocument(receipt).toJson()));
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
        QVERIFY(GnomeActivation::activateBridgeOnly(f.options,f.runtime()).ok);
        receipt=QJsonDocument::fromJson(read(f.receipt())).object();receipt.insert("state","prepared");
        const auto bytes=QJsonDocument(receipt).toJson();QVERIFY(write(f.receipt(),bytes));
        QVERIFY(!GnomeActivation::activateBridgeOnly(f.options,f.runtime()).ok);QCOMPARE(read(f.receipt()),bytes);
        QVERIFY(!GnomeActivation::activate(f.options,f.runtime()).ok);QCOMPARE(read(f.receipt()),bytes);
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
    }
    void appliedOldReceiptDoesNotClaimLoadedV2CodeReadyAfterUpgrade(){
        Fixture f;QVERIFY(f.setup());QVERIFY(GnomeActivation::activateBridgeOnly(f.options,f.runtime()).ok);
        auto receipt=QJsonDocument::fromJson(read(f.receipt())).object();receipt.insert("installedVersion",2);
        QVERIFY(write(f.receipt(),QJsonDocument(receipt).toJson()));
        f.snapshot.extensions[f.uuid].version=2;f.refresh();
        const int changes=f.changes.size();
        const auto result=GnomeActivation::activateBridgeOnly(f.options,f.runtime());
        QVERIFY2(result.ok,qPrintable(result.message));QVERIFY(result.message.contains("pending-login"));
        QCOMPARE(f.changes.size(),changes);QVERIFY(!QFileInfo::exists(f.prefs()));
        QVERIFY(read(f.retry()).contains("activate-gnome-bridge --prefix"));
    }

    void activationIsPerUserAndWaitsForActualActorReadiness_data(){
        QTest::addColumn<QString>("user");
        QTest::newRow("ordinary")<<QStringLiteral("cofounder");
        QTest::newRow("unicode-literal-path")<<QStringLiteral("User Ω space % '$=\\");
    }
    void activationIsPerUserAndWaitsForActualActorReadiness(){
        QFETCH(QString,user);Fixture f;QVERIFY2(f.setup(user),qPrintable(f.error));
        const auto result=GnomeActivation::activate(f.options,f.runtime());QVERIFY2(result.ok,qPrintable(result.message));
        QVERIFY(QJsonDocument::fromJson(read(f.prefs())).object().value("enabled").toBool());
        QCOMPARE(QFile::permissions(f.prefs())&(QFile::ReadOwner|QFile::WriteOwner|QFile::ReadGroup|QFile::WriteGroup|QFile::ReadOther|QFile::WriteOther),QFile::ReadOwner|QFile::WriteOwner);
        QVERIFY(f.snapshot.extensions.value(f.uuid).enabled);QCOMPARE(f.ownChanges(true),1);
        for(const auto &change:f.changes)QCOMPARE(change.uuid,f.uuid);
        QVERIFY(f.snapshot.extensions.value("unrelated@example.invalid").enabled);
        QVERIFY(QFileInfo::exists(f.receipt()));QVERIFY(!QFileInfo::exists(f.retry()));
        const int changes=f.changes.size();
        QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);QCOMPARE(f.changes.size(),changes);
        QVERIFY(GnomeActivation::status(f.options,f.runtime()).ok);
    }
    void unsupportedSessionAndGlobalUserExtensionPolicyAreNotOverridden_data(){
        QTest::addColumn<bool>("supported");QTest::newRow("not-gnome")<<false;QTest::newRow("extensions-disabled")<<true;
    }
    void unsupportedSessionAndGlobalUserExtensionPolicyAreNotOverridden(){
        QFETCH(bool,supported);Fixture f;QVERIFY(f.setup());f.snapshot.supported=supported;f.snapshot.userExtensionsEnabled=false;
        QVERIFY(!GnomeActivation::activate(f.options,f.runtime()).ok);QVERIFY(f.changes.isEmpty());
        QVERIFY(!QFileInfo::exists(f.prefs()));QVERIFY(!QFileInfo::exists(f.receipt()));
    }
    void actualUnsupportedKdeGuardDoesNotUseMockRuntime(){
        Fixture f;QVERIFY(f.setup());QProcess process;auto env=QProcessEnvironment::systemEnvironment();
        env.insert("XDG_CURRENT_DESKTOP","KDE");env.insert("XDG_DATA_HOME",f.options.dataHome);env.insert("XDG_CONFIG_HOME",f.options.configHome);
        process.setProcessEnvironment(env);process.start(QCoreApplication::applicationFilePath(),{"--unsupported-fixture",f.options.prefix,f.options.dataHome,f.options.configHome});
        QVERIFY(process.waitForStarted(1500));QVERIFY(process.waitForFinished(3000));QCOMPARE(process.exitStatus(),QProcess::NormalExit);QCOMPARE(process.exitCode(),0);
        const auto reply=QJsonDocument::fromJson(process.readAllStandardOutput()).object();QVERIFY(reply.value("rejected").toBool());
        QVERIFY(reply.value("reason").toString().contains("GNOME",Qt::CaseInsensitive));QVERIFY(!QFileInfo::exists(f.prefs()));QVERIFY(!QFileInfo::exists(f.receipt()));
    }
    void invalidOrForeignPreferencesArePreserved_data(){
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("wrong-enabled-type")<<QByteArray("{\"schemaVersion\":1,\"enabled\":\"true\"}");
        QTest::newRow("unknown-key")<<QByteArray("{\"schemaVersion\":1,\"enabled\":false,\"command\":\"foreign\"}");
        QTest::newRow("malformed")<<QByteArray("foreign settings\n");
        QTest::newRow("oversized-private-document")<<(preference(false)+QByteArray(17000,' '));
    }
    void invalidOrForeignPreferencesArePreserved(){
        QFETCH(QByteArray,bytes);Fixture f;QVERIFY(f.setup());QVERIFY(write(f.prefs(),bytes));
        QVERIFY(!GnomeActivation::activate(f.options,f.runtime()).ok);QCOMPARE(read(f.prefs()),bytes);QVERIFY(f.changes.isEmpty());QVERIFY(!QFileInfo::exists(f.receipt()));
    }
    void aSymlinkPreferenceOrForeignPendingAutostartCannotBeClaimed_data(){
        QTest::addColumn<bool>("symlink");QTest::newRow("preference-symlink")<<true;QTest::newRow("foreign-retry")<<false;
    }
    void aSymlinkPreferenceOrForeignPendingAutostartCannotBeClaimed(){
        QFETCH(bool,symlink);Fixture f;QVERIFY(f.setup());const QString outside=f.root.filePath("foreign.txt");QVERIFY(write(outside,"preserve foreign bytes\n"));
        if(symlink){QVERIFY(QDir().mkpath(QFileInfo(f.prefs()).absolutePath()));QVERIFY(QFile::link(outside,f.prefs()));}
        else {f.snapshot.extensions[f.uuid].found=false;QVERIFY(write(f.retry(),"unowned autostart\n"));}
        QVERIFY(!GnomeActivation::activate(f.options,f.runtime()).ok);QCOMPARE(read(outside),QByteArray("preserve foreign bytes\n"));QVERIFY(f.changes.isEmpty());
        if(!symlink)QCOMPARE(read(f.retry()),QByteArray("unowned autostart\n"));
    }
    void missingOrOldExtensionIsPendingLoginUntilTheOwnedVersionIsDiscoverable_data(){
        QTest::addColumn<bool>("old");QTest::newRow("not-discovered")<<false;QTest::newRow("cached-old-version")<<true;
    }
    void missingOrOldExtensionIsPendingLoginUntilTheOwnedVersionIsDiscoverable(){
        QFETCH(bool,old);Fixture f;QVERIFY(f.setup());f.snapshot.extensions[f.uuid].found=old;f.snapshot.extensions[f.uuid].version=old?2:0;
        const auto result=GnomeActivation::activate(f.options,f.runtime());QVERIFY2(result.ok,qPrintable(result.message));
        QVERIFY(result.message.contains("login",Qt::CaseInsensitive));QVERIFY(f.changes.isEmpty());
        QVERIFY(QFileInfo::exists(f.receipt()));QVERIFY(QFileInfo::exists(f.retry()));
        QVERIFY(QJsonDocument::fromJson(read(f.prefs())).object().value("enabled").toBool());
        QVERIFY(read(f.retry()).contains("OnlyShowIn=GNOME"));
        f.snapshot.extensions[f.uuid].found=true;f.snapshot.extensions[f.uuid].version=3;
        QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);QCOMPARE(f.ownChanges(true),1);QVERIFY(!QFileInfo::exists(f.retry()));
    }
    void activationFailureRestoresPreferenceAndIntroducedEnableChoice(){
        Fixture f;QVERIFY(f.setup());const QByteArray original=preference(false);QVERIFY(write(f.prefs(),original));
        f.failSet=[&](const QString &uuid,bool enabled){return uuid==f.uuid&&enabled;};
        QVERIFY(!GnomeActivation::activate(f.options,f.runtime()).ok);QCOMPARE(read(f.prefs()),original);QVERIFY(!f.snapshot.extensions.value(f.uuid).enabled);
    }
    void readinessRequiresHonestActorGeometryAndNoEffectiveDockConflict_data(){
        QTest::addColumn<QString>("kind");
        for(const char *kind:{"actor-count","invalid-size","fractional-monitor","effective-dock-conflict","foreign-dock-claim"})QTest::newRow(kind)<<QString::fromLatin1(kind);
    }
    void readinessRequiresHonestActorGeometryAndNoEffectiveDockConflict(){
        QFETCH(QString,kind);Fixture f;QVERIFY(f.setup());
        if(kind=="effective-dock-conflict")f.snapshot.extensions[GnomeActivation::knownDockIds().first()]={true,true,true,1,1,f.root.filePath("existing-dock"),{}};
        f.alterTaskbar=[&](QJsonObject &status){
            if(kind=="actor-count")status.insert("actorCount",2);
            if(kind=="foreign-dock-claim")status.insert("ownedDockUUIDs",QJsonArray{"unrelated@example.invalid"});
            if(kind=="invalid-size"||kind=="fractional-monitor"){
                auto reserved=status.value("reserved").toObject();reserved.insert(kind=="invalid-size"?"width":"monitor",kind=="invalid-size"?-1:0.5);status.insert("reserved",reserved);
            }
        };
        QVERIFY(!GnomeActivation::activate(f.options,f.runtime()).ok);
        for(const auto &change:f.changes)QCOMPARE(change.uuid,f.uuid);
        QVERIFY(f.snapshot.extensions.value("unrelated@example.invalid").enabled);
        if(kind=="effective-dock-conflict")QVERIFY(f.snapshot.extensions.value(GnomeActivation::knownDockIds().first()).enabled);
    }
    void priorEnabledBridgeRemainsEnabledAfterTaskbarRestoration(){
        Fixture f;QVERIFY(f.setup());f.snapshot.extensions[f.uuid].enabled=true;f.snapshot.extensions[f.uuid].state=1;f.refresh();
        QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);QCOMPARE(f.ownChanges(true),0);
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);QVERIFY(f.snapshot.extensions.value(f.uuid).enabled);QCOMPARE(f.ownChanges(false),0);
        QVERIFY(!QFileInfo::exists(f.prefs()));QVERIFY(!QFileInfo::exists(f.receipt()));
    }
    void revertRestoresPriorPreferenceBytesAndPreservesUnrelatedExtensions(){
        Fixture f;QVERIFY(f.setup());const auto original=preference(false);QVERIFY(write(f.prefs(),original));
        QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
        QCOMPARE(read(f.prefs()),original);QVERIFY(!f.snapshot.extensions.value(f.uuid).enabled);
        QVERIFY(f.snapshot.extensions.value("unrelated@example.invalid").enabled);QVERIFY(!QFileInfo::exists(f.receipt()));
    }
    void previouslyEnabledTaskbarRemainsActiveWhenOwnershipIsReleased(){
        Fixture f;QVERIFY(f.setup());const auto prior=preference(true);QVERIFY(write(f.prefs(),prior));
        f.snapshot.extensions[f.uuid].enabled=true;f.snapshot.extensions[f.uuid].state=1;f.refresh();
        QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
        QCOMPARE(read(f.prefs()),prior);QVERIFY(f.snapshot.extensions.value(f.uuid).enabled);QCOMPARE(f.ownChanges(false),0);
        QVERIFY(f.snapshot.bridgeStatus.value("taskbar").toObject().value("enabled").toBool());QVERIFY(!QFileInfo::exists(f.receipt()));
    }
    void laterGlobalExtensionPolicyChangeRetainsRecoveryWithoutGuessingDesiredState(){
        Fixture f;QVERIFY(f.setup());QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);
        const auto prefs=read(f.prefs()),receipt=read(f.receipt());const int changes=f.changes.size();
        f.snapshot.userExtensionsEnabled=false;f.snapshot.extensions[f.uuid].enabled=false;f.snapshot.extensions[f.uuid].state=2;f.snapshot.bridgeAvailable=false;
        QVERIFY(!GnomeActivation::revert(f.options,f.runtime()).ok);QCOMPARE(read(f.prefs()),prefs);QCOMPARE(read(f.receipt()),receipt);QCOMPARE(f.changes.size(),changes);
        QVERIFY(!InstallManager::uninstall(f.options).ok);
    }
    void pendingLoginEntryRoundTripsLiteralUserPathsThroughNativeGio(){
        Fixture f;QVERIFY(f.setup(QStringLiteral("User Ω space % \" '$=\\")));f.snapshot.extensions[f.uuid].found=false;
        QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);
        const QString executable=QDir(f.options.prefix).filePath("bin/desktop-monitor-manage");
        QVERIFY(QFile::remove(executable));QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(),executable));
        QVERIFY(QFile::setPermissions(executable,QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner|QFile::ReadGroup|QFile::ExeGroup|QFile::ReadOther|QFile::ExeOther));
        const QString gio=QStandardPaths::findExecutable("gio");QVERIFY2(!gio.isEmpty(),"Native desktop-entry validation requires gio (libglib2.0-bin)");
        QProcess process;auto env=QProcessEnvironment::systemEnvironment();env.insert("XDG_DATA_HOME",f.options.dataHome);env.insert("XDG_CONFIG_HOME",f.options.configHome);
        env.insert("XDG_CURRENT_DESKTOP","GNOME");env.insert("DBUS_SESSION_BUS_ADDRESS","unix:path="+f.root.filePath("no-session-bus"));process.setProcessEnvironment(env);
        process.start(gio,{"launch",f.retry()});QVERIFY(process.waitForStarted(1500));QVERIFY(process.waitForFinished(3000));
        QCOMPARE(process.exitStatus(),QProcess::NormalExit);QVERIFY2(process.exitCode()==0,process.readAllStandardError().constData());
        const QString marker=QDir(f.options.prefix).filePath("bin/gnome-retry-observed.json");QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(marker),3000);
        const auto observed=QJsonDocument::fromJson(read(marker)).object();const auto args=observed.value("arguments").toArray();
        QCOMPARE(args.size(),8);QCOMPARE(observed.value("cwd").toString(),QDir(f.options.prefix).filePath("bin"));QCOMPARE(args.at(1).toString(),QStringLiteral("activate-gnome"));
        QCOMPARE(args.at(3).toString(),f.options.prefix);QCOMPARE(args.at(5).toString(),f.options.dataHome);QCOMPARE(args.at(7).toString(),f.options.configHome);
    }
    void laterUserDisabledPreferenceIsPreserved(){
        Fixture f;QVERIFY(f.setup());QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);
        const QByteArray user="{\"enabled\":false,\"schemaVersion\":1}\n";QVERIFY(write(f.prefs(),user));f.refresh();
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);QCOMPARE(read(f.prefs()),user);
    }
    void fallbackRestoresOnlyKnownRecordedStillDisabledDocks(){
        Fixture f;QVERIFY(f.setup());QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);
        f.autoBridge=false;f.snapshot.bridgeAvailable=false;
        const auto known=GnomeActivation::knownDockIds();QVERIFY(known.size()>=2);
        f.snapshot.extensions[known[0]]={true,false,true,2,1,f.root.filePath("dock-one"),{}};
        f.snapshot.extensions[known[1]]={true,true,true,1,1,f.root.filePath("dock-two"),{}};
        const QJsonObject ledger{{"schemaVersion",1},{"extensionUuid",f.uuid},{"disabledDocks",QJsonArray{known[0],known[1]}}};
        QVERIFY(write(GnomeActivation::dockLedgerPath(f.options.configHome),QJsonDocument(ledger).toJson()));
        QVERIFY(GnomeActivation::revert(f.options,f.runtime()).ok);
        QVERIFY(f.snapshot.extensions.value(known[0]).enabled);QVERIFY(f.snapshot.extensions.value(known[1]).enabled);
        int first=0,second=0;for(const auto &change:f.changes){if(change.uuid==known[0]&&change.enabled)++first;if(change.uuid==known[1])++second;}
        QCOMPARE(first,1);QCOMPARE(second,0);QVERIFY(f.snapshot.extensions.value("unrelated@example.invalid").enabled);
    }
    void unknownDockLedgerClaimIsNotUsedToEnableForeignExtensions(){
        Fixture f;QVERIFY(f.setup());QVERIFY(GnomeActivation::activate(f.options,f.runtime()).ok);f.autoBridge=false;f.snapshot.bridgeAvailable=false;
        const auto ledger=QJsonObject{{"schemaVersion",1},{"extensionUuid",f.uuid},{"disabledDocks",QJsonArray{"unrelated@example.invalid"}}};
        const auto bytes=QJsonDocument(ledger).toJson();const auto path=GnomeActivation::dockLedgerPath(f.options.configHome);QVERIFY(write(path,bytes));
        const int changes=f.changes.size();QVERIFY(!GnomeActivation::revert(f.options,f.runtime()).ok);
        for(int i=changes;i<f.changes.size();++i)QVERIFY(f.changes[i].uuid!="unrelated@example.invalid");
        QCOMPARE(read(path),bytes);QVERIFY(QFileInfo::exists(f.receipt()));
    }
};
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);const auto args=app.arguments();
    if(args.size()==8&&args[1]=="activate-gnome"&&args[2]=="--prefix"&&args[4]=="--data-home"&&args[6]=="--config-home"){
        const auto marker=QJsonDocument(QJsonObject{{"cwd",QDir::currentPath()},{"arguments",QJsonArray::fromStringList(args)}}).toJson();
        return write(QCoreApplication::applicationDirPath()+"/gnome-retry-observed.json",marker)?0:1;
    }
    if(args.size()==5&&args[1]=="--unsupported-fixture"){
        const auto result=GnomeActivation::activate({args[2],args[3],args[4]});
        QTextStream(stdout)<<QJsonDocument(QJsonObject{{"rejected",!result.ok},{"reason",result.message}}).toJson(QJsonDocument::Compact)<<Qt::endl;
        return result.ok?1:0;
    }
    GnomeActivationTest test;return QTest::qExec(&test,argc,argv);
}
#include "gnome_activation.moc"
