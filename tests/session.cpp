#include "SessionLifecycle.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

namespace {
bool write(const QString &path,const QByteArray &bytes,bool executable=false){
    if(!QDir().mkpath(QFileInfo(path).absolutePath()))return false;
    QFile f(path);if(!f.open(QIODevice::WriteOnly)||f.write(bytes)!=bytes.size())return false;f.close();
    auto mode=QFile::ReadOwner|QFile::WriteOwner|QFile::ReadGroup|QFile::ReadOther;
    if(executable)mode|=QFile::ExeOwner|QFile::ExeGroup|QFile::ExeOther;
    return QFile::setPermissions(path,mode);
}
QByteArray read(const QString &path){QFile f(path);return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray();}
struct Environment {
    QByteArray desktop=qgetenv("XDG_CURRENT_DESKTOP"),session=qgetenv("XDG_SESSION_TYPE");
    bool hadDesktop=qEnvironmentVariableIsSet("XDG_CURRENT_DESKTOP"),hadSession=qEnvironmentVariableIsSet("XDG_SESSION_TYPE");
    Environment(){qputenv("XDG_CURRENT_DESKTOP","KDE");qputenv("XDG_SESSION_TYPE","wayland");}
    ~Environment(){if(hadDesktop)qputenv("XDG_CURRENT_DESKTOP",desktop);else qunsetenv("XDG_CURRENT_DESKTOP");if(hadSession)qputenv("XDG_SESSION_TYPE",session);else qunsetenv("XDG_SESSION_TYPE");}
};
struct Fixture {
    Environment environment;
    QTemporaryDir root{QCoreApplication::applicationDirPath()+QStringLiteral("/session-case-XXXXXX")};
    InstallManager::Options options;
    QString stage;
    QJsonObject status{{QStringLiteral("running"),false}};
    QStringList events;
    bool active=false,legacyActive=false,readyOnStart=true,failStart=false,failStop=false,failRevert=false;
    QString foreignFragment,dropIns,overriddenCommand;
    qint64 unitPid=654321,controlPid=654321;
    int waits=0,bridgeStopDelay=0;
    bool filesPresentAtStop=false,stoppedBeforeRevert=false;
    QString app()const{return QDir(options.prefix).filePath(QStringLiteral("bin/desktop-monitor-v2"));}
    bool payload(const QString &directory,const QByteArray &revision){
        for(const auto &path:InstallManager::payloadPaths())if(!write(QDir(directory).filePath(path),revision,path.startsWith(QStringLiteral("bin/"))))return false;
        return true;
    }
    bool setup(){
        if(!root.isValid())return false;
        options={root.filePath("installation"),root.filePath("data"),root.filePath("config")};
        stage=root.filePath("stage");return payload(stage,"old payload\n")&&InstallManager::install(stage,options).ok;
    }
    QJsonObject renderer(qint64 process)const{return {{QStringLiteral("running"),true},{QStringLiteral("executable"),app()},
        {QStringLiteral("pid"),process},{QStringLiteral("surfaceVisible"),true},{QStringLiteral("desktopSurface"),true},
        {QStringLiteral("normalWindowFallback"),false}};}
    QString properties(const QString &name)const{
        const bool legacy=name!=InstallManager::serviceName();
        if(legacy&&!legacyActive)return QStringLiteral("LoadState=not-found\n");
        const auto command=legacy?QStringLiteral("{ path=/usr/bin/env ; argv[]=/usr/bin/env --chdir ")+QDir(options.prefix).filePath("bin")+QStringLiteral(" -- ./desktop-monitor-v2 --session ; ignore_errors=no ; }"):
            QStringLiteral("{ path=")+app()+QStringLiteral(" ; argv[]=")+app()+QStringLiteral(" --session ; ignore_errors=no ; }");
        return QStringLiteral("LoadState=loaded\nFragmentPath=%1\nSourcePath=%2\nDropInPaths=%3\nExecStart=%4\nMainPID=%5\nActiveState=%6\nRestart=%7\n")
            .arg(legacy?root.filePath("runtime/systemd/generator/app.service"):(foreignFragment.isEmpty()?InstallManager::servicePath(options.configHome):foreignFragment),
                 legacy?InstallManager::launcherPath(options.configHome):QString(),dropIns,
                 overriddenCommand.isEmpty()?command:overriddenCommand)
            .arg((legacy?legacyActive:active)?(legacy?123456:unitPid):0)
            .arg((legacy?legacyActive:active)?QStringLiteral("active"):QStringLiteral("inactive"),legacy?QStringLiteral("no"):QStringLiteral("always"));
    }
    SessionLifecycle::Runtime runtime(){
        SessionLifecycle::Runtime r;
        r.checkSession=[this](const InstallManager::Options &o){events.append("check-session");return InstallManager::Result{o.prefix==options.prefix,QString()};};
        r.inspect=[this](QString *error){error->clear();events.append("inspect");return status;};
        r.systemctl=[this](const QStringList &args){
            events.append(args.join(QLatin1Char(' ')));
            const auto command=args.value(0);
            if(!QStringList{"show","start","stop","daemon-reload","import-environment"}.contains(command))
                return InstallManager::Result{false,"unexpected systemctl operation"};
            if(QStringList{"show","start","stop"}.contains(command)
               &&args.value(1)!=InstallManager::serviceName()
               &&args.value(1)!="app-org.desktopmonitor.CyberdeckV2@autostart.service")
                return InstallManager::Result{false,"unexpected service identity"};
            if(command=="show")return InstallManager::Result{true,properties(args.value(1))};
            if(args.value(0)=="stop"){
                filesPresentAtStop=QFileInfo::exists(app())&&QFileInfo::exists(InstallManager::manifestPath(options.prefix));
                if(failStop)return InstallManager::Result{false,"stop failed"};
                if(args.value(1)==InstallManager::serviceName()){
                    const bool stoppedRenderer=active&&status.value("pid").toInteger()==unitPid;active=false;
                    if(stoppedRenderer)status={{QStringLiteral("running"),false}};
                }else{
                    legacyActive=false;
                    if(status.value("pid").toInteger()==123456)status={{QStringLiteral("running"),false}};
                }
                return InstallManager::Result{true,{}};
            }
            if(args.value(0)=="start"){
                if(failStart)return InstallManager::Result{false,"start failed"};
                active=true;if(readyOnStart)status=renderer(controlPid);return InstallManager::Result{true,{}};
            }
            return InstallManager::Result{true,{}};
        };
        r.stop=[this](){events.append("ipc-stop");if(failStop)return InstallManager::Result{false,"stop failed"};status={{QStringLiteral("running"),false}};return InstallManager::Result{true,{}};};
        r.bridge=[this](const QString &action){
            events.append("bridge-"+action);
            if(action=="Start")status={{QStringLiteral("running"),true},{QStringLiteral("executable"),app()},{QStringLiteral("ownedWindows"),1},{QStringLiteral("childRunning"),true},{QStringLiteral("wanted"),true},{QStringLiteral("restartPending"),false}};
            else {status.insert("running",false);status.insert("state","stopping");status.insert("ownedWindows",0);status.insert("wanted",false);status.insert("restartPending",false);status.insert("childRunning",bridgeStopDelay>0);if(!bridgeStopDelay)status.insert("state","stopped");}
            return InstallManager::Result{true,{}};
        };
        r.wait=[this](int){++waits;if(bridgeStopDelay>0&&!--bridgeStopDelay){status.insert("childRunning",false);status.insert("state","stopped");}};
        r.revertTaskbar=[this](const InstallManager::Options &){events.append("revert-taskbar");stoppedBeforeRevert=!active&&!status.value("running").toBool()&&!status.value("childRunning").toBool();return InstallManager::Result{!failRevert,failRevert?QStringLiteral("revert failed"):QString()};};
        return r;
    }
    bool changedRuntime()const{for(const auto &event:events)if(event.startsWith("stop ")||event.startsWith("start ")||event=="daemon-reload"||event=="ipc-stop"||event.startsWith("bridge-")||event=="revert-taskbar")return true;return false;}
};
}
class SessionTest final:public QObject {
    Q_OBJECT
private slots:
    void init(){QTest::failOnWarning(QRegularExpression(QStringLiteral(".*")));}
    void startsOwnedUnitAndWaitsForItsActualVisibleRenderer(){
        Fixture f;QVERIFY(f.setup());const auto result=SessionLifecycle::start(f.options,f.runtime());QVERIFY2(result.ok,qPrintable(result.message));
        const int reload=f.events.indexOf("daemon-reload"),started=f.events.indexOf("start "+InstallManager::serviceName());
        QVERIFY(reload>=0);QVERIFY(started>reload);
        QCOMPARE(f.status.value("pid").toInteger(),f.unitPid);QVERIFY(f.status.value("surfaceVisible").toBool());
    }
    void acceptedServiceStartIsNotSufficientWithoutReadySurfaceOrMatchingPid_data(){
        QTest::addColumn<bool>("mismatch");QTest::newRow("no-surface")<<false;QTest::newRow("stale-foreground-pid")<<true;
    }
    void acceptedServiceStartIsNotSufficientWithoutReadySurfaceOrMatchingPid(){
        QFETCH(bool,mismatch);Fixture f;QVERIFY(f.setup());if(mismatch)f.controlPid=f.unitPid+1;else f.readyOnStart=false;
        QVERIFY(!SessionLifecycle::start(f.options,f.runtime()).ok);QVERIFY(f.waits>0);QVERIFY(QFileInfo::exists(InstallManager::manifestPath(f.options.prefix)));
    }
    void wrongLoadedServiceCannotBeStoppedOrStarted_data(){
        QTest::addColumn<QString>("kind");for(const char *s:{"fragment","dropin","command"})QTest::newRow(s)<<QString::fromLatin1(s);
    }
    void wrongLoadedServiceCannotBeStoppedOrStarted(){
        QFETCH(QString,kind);Fixture f;QVERIFY(f.setup());f.active=true;f.status=f.renderer(f.unitPid);
        if(kind=="fragment")f.foreignFragment=f.root.filePath("foreign.service");
        if(kind=="dropin")f.dropIns=f.root.filePath("foreign.conf");
        if(kind=="command")f.overriddenCommand=QStringLiteral("{ path=/unrelated/app ; argv[]=/unrelated/app --session ; ignore_errors=no ; }");
        SessionLifecycle::Pause paused;QVERIFY(!SessionLifecycle::pause(f.options,&paused,f.runtime()).ok);QVERIFY(!f.changedRuntime());
        QVERIFY(QFileInfo::exists(f.app()));QVERIFY(f.active);
    }
    void wrongPrefixRendererAndModifiedOwnedFilesAreRefusedBeforeStop(){
        Fixture f;QVERIFY(f.setup());f.active=true;f.status=f.renderer(f.unitPid);f.status.insert("executable",f.root.filePath("other/bin/desktop-monitor-v2"));
        QVERIFY(!SessionLifecycle::uninstall(f.options,f.runtime()).ok);QVERIFY(!f.changedRuntime());
        f.events.clear();f.status=f.renderer(f.unitPid);QVERIFY(write(f.app(),"user modification\n",true));
        QVERIFY(!SessionLifecycle::start(f.options,f.runtime()).ok);QVERIFY(f.events.isEmpty());
    }
    void generatedLegacyRendererIsStoppedBeforeDedicatedUnitTakesOver(){
        Fixture f;QVERIFY(f.setup());f.legacyActive=true;f.status=f.renderer(123456);
        const auto result=SessionLifecycle::start(f.options,f.runtime());QVERIFY2(result.ok,qPrintable(result.message));
        const auto stopped=f.events.indexOf("stop app-org.desktopmonitor.CyberdeckV2@autostart.service");
        const auto started=f.events.indexOf("start "+InstallManager::serviceName());QVERIFY(stopped>=0&&started>stopped);QVERIFY(!f.legacyActive);QCOMPARE(f.status.value("pid").toInteger(),f.unitPid);
    }
    void managedUninstallStopsBeforeTaskbarRestorationAndFileRemoval(){
        Fixture f;QVERIFY(f.setup());f.active=true;f.status=f.renderer(f.unitPid);
        const auto result=SessionLifecycle::uninstall(f.options,f.runtime());QVERIFY2(result.ok,qPrintable(result.message));
        QVERIFY(f.filesPresentAtStop);QVERIFY(f.stoppedBeforeRevert);QVERIFY(!f.active);
        QVERIFY(!QFileInfo::exists(f.app()));QVERIFY(!QFileInfo::exists(InstallManager::manifestPath(f.options.prefix)));QVERIFY(!QFileInfo::exists(InstallManager::servicePath(f.options.configHome)));
    }
    void stopFailurePreventsTaskbarChangesAndFileRemoval(){
        Fixture f;QVERIFY(f.setup());f.active=true;f.status=f.renderer(f.unitPid);f.failStop=true;
        QVERIFY(!SessionLifecycle::uninstall(f.options,f.runtime()).ok);QVERIFY(!f.events.contains("revert-taskbar"));QVERIFY(QFileInfo::exists(f.app()));QVERIFY(f.active);
    }
    void failedTaskbarRestorationResumesTheVerifiedOwnedSession(){
        Fixture f;QVERIFY(f.setup());f.active=true;f.status=f.renderer(f.unitPid);f.failRevert=true;
        QVERIFY(!SessionLifecycle::uninstall(f.options,f.runtime()).ok);QVERIFY(f.active);QVERIFY(QFileInfo::exists(f.app()));
        const int reverted=f.events.indexOf("revert-taskbar"),started=f.events.indexOf("start "+InstallManager::serviceName());
        QVERIFY(reverted>=0);QVERIFY(started>reverted);
    }
    void gnomeUninstallWaitsForChildExitNotJustStopAcknowledgement(){
        Fixture f;QVERIFY(f.setup());qputenv("XDG_CURRENT_DESKTOP","GNOME");f.bridgeStopDelay=3;
        f.status={{"running",true},{"executable",f.app()},{"ownedWindows",1},{"childRunning",true},{"wanted",true}};
        const auto result=SessionLifecycle::uninstall(f.options,f.runtime());QVERIFY2(result.ok,qPrintable(result.message));
        QVERIFY(f.waits>=3);QVERIFY(f.stoppedBeforeRevert);QVERIFY(!QFileInfo::exists(f.app()));
    }
    void invalidUpgradeDoesNotPauseTheRunningInstallation(){
        Fixture f;QVERIFY(f.setup());f.active=true;f.status=f.renderer(f.unitPid);
        QVERIFY(!SessionLifecycle::install(f.root.filePath("missing-stage"),f.options,f.runtime()).ok);QVERIFY(f.events.isEmpty());QVERIFY(f.active);
    }
    void upgradePausesBeforeReplacingPayloadAndLeavesStartupToSessionStart(){
        Fixture f;QVERIFY(f.setup());f.active=true;f.status=f.renderer(f.unitPid);const auto next=f.root.filePath("new-stage");QVERIFY(f.payload(next,"new payload\n"));
        const auto result=SessionLifecycle::install(next,f.options,f.runtime());QVERIFY2(result.ok,qPrintable(result.message));
        QVERIFY(f.filesPresentAtStop);QVERIFY(!f.active);QCOMPARE(read(f.app()),QByteArray("new payload\n"));
        QVERIFY(!f.events.contains("start "+InstallManager::serviceName()));
    }
    void importsOnlyPresentGraphicalSessionKeysBeforeOwnedStart(){
        Fixture f;QVERIFY(f.setup());QVERIFY(SessionLifecycle::start(f.options,f.runtime()).ok);
        const QStringList allowed{"DISPLAY","WAYLAND_DISPLAY","XAUTHORITY","XDG_SESSION_TYPE","XDG_CURRENT_DESKTOP","DBUS_SESSION_BUS_ADDRESS","XDG_RUNTIME_DIR"};
        int imported=-1;for(int i=0;i<f.events.size();++i)if(f.events[i].startsWith("import-environment")){
            imported=i;const auto names=f.events[i].split(QLatin1Char(' ')).mid(1);
            for(const auto &name:names){QVERIFY(allowed.contains(name));QVERIFY(qEnvironmentVariableIsSet(name.toUtf8().constData()));}
            QVERIFY(names.contains("XDG_SESSION_TYPE"));QVERIFY(names.contains("XDG_CURRENT_DESKTOP"));
        }
        QVERIFY(imported>=0);QVERIFY(imported<f.events.indexOf("start "+InstallManager::serviceName()));
    }
    void graphicalPreflightFailureDoesNotPauseOrReplaceAnInstallation(){
        Fixture f;QVERIFY(f.setup());f.active=true;f.status=f.renderer(f.unitPid);const auto next=f.root.filePath("new-stage");QVERIFY(f.payload(next,"new payload\n"));
        auto runtime=f.runtime();runtime.checkSession=[&](const InstallManager::Options &){f.events.append("check-session");return InstallManager::Result{false,"not a graphical session"};};
        QVERIFY(!SessionLifecycle::install(next,f.options,runtime).ok);QVERIFY(!f.changedRuntime());QVERIFY(f.active);QCOMPARE(read(f.app()),QByteArray("old payload\n"));
    }
    void pendingGnomeLoginIsReportedWithoutInventingRendererReadiness(){
        Fixture f;QVERIFY(f.setup());qputenv("XDG_CURRENT_DESKTOP","GNOME");auto runtime=f.runtime();
        runtime.bridge=[](const QString &){return InstallManager::Result{true,QStringLiteral("{\"pendingLogin\":true}")};};
        const auto result=SessionLifecycle::start(f.options,runtime);QVERIFY(result.ok);
        QVERIFY(QJsonDocument::fromJson(result.message.toUtf8()).object().value("pendingLogin").toBool());QVERIFY(!f.status.value("running").toBool());
    }
    void oldGnomeStoppingStateWithoutChildFieldsIsNotTreatedAsExited(){
        Fixture f;QVERIFY(f.setup());qputenv("XDG_CURRENT_DESKTOP","GNOME");f.bridgeStopDelay=3;
        f.status={{"running",true},{"executable",f.app()},{"ownedWindows",1},{"state","running"}};
        auto runtime=f.runtime();runtime.bridge=[&](const QString &action){f.events.append("bridge-"+action);f.status={{"running",false},{"ownedWindows",0},{"state","stopping"}};return InstallManager::Result{true,{}};};
        const auto result=SessionLifecycle::uninstall(f.options,runtime);QVERIFY2(result.ok,qPrintable(result.message));QVERIFY(f.waits>=3);QVERIFY(f.stoppedBeforeRevert);
    }
    void activatingOwnedUnitWithoutControlSocketIsStoppedBeforeUpgrade(){
        Fixture f;QVERIFY(f.setup());const auto next=f.root.filePath("new-stage");QVERIFY(f.payload(next,"new payload\n"));
        auto runtime=f.runtime();const auto base=runtime.systemctl;
        runtime.systemctl=[&](const QStringList &args){auto result=base(args);if(args.value(0)=="show"&&args.value(1)==InstallManager::serviceName())result.message.replace("ActiveState=inactive","ActiveState=activating");return result;};
        const auto result=SessionLifecycle::install(next,f.options,runtime);QVERIFY2(result.ok,qPrintable(result.message));
        QVERIFY(f.events.contains("stop "+InstallManager::serviceName()));QVERIFY(f.filesPresentAtStop);QCOMPARE(read(f.app()),QByteArray("new payload\n"));
    }
    void missingGnomeBridgeDoesNotProveTheKnownChildExited(){
        Fixture f;QVERIFY(f.setup());qputenv("XDG_CURRENT_DESKTOP","GNOME");f.status=f.renderer(f.unitPid);
        auto runtime=f.runtime();runtime.bridge=[](const QString &){return InstallManager::Result{false,"bridge unavailable"};};
        QVERIFY(!SessionLifecycle::uninstall(f.options,runtime).ok);
        QVERIFY(QFileInfo::exists(f.app()));QVERIFY(!f.events.contains("revert-taskbar"));
    }
};
QTEST_GUILESS_MAIN(SessionTest)
#include "session.moc"
