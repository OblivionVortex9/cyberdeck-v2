#include "SessionLifecycle.h"
#include "DesktopControl.h"
#include "GnomeActivation.h"
#include "PlasmaActivation.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QThread>
#include <cmath>
#include <unistd.h>

namespace SessionLifecycle {
namespace {
const QString bridgeBus=QStringLiteral("org.desktopmonitor.CyberdeckV2.Gnome");
const QString bridgePath=QStringLiteral("/org/desktopmonitor/CyberdeckV2/Gnome");
const QString legacyUnit=QStringLiteral("app-org.desktopmonitor.CyberdeckV2@autostart.service");
Result fail(const QString &message){return {false,message};}
bool gnome(){return InstallManager::isGnomeDesktop(qEnvironmentVariable("XDG_CURRENT_DESKTOP")) && qEnvironmentVariable("XDG_SESSION_TYPE").compare(QStringLiteral("wayland"),Qt::CaseInsensitive)==0;}
QString executable(const Options &o){return QDir(o.prefix).filePath(QStringLiteral("bin/desktop-monitor-v2"));}
QString physical(const QString &path){const QFileInfo info(path);return info.exists()?info.canonicalFilePath():QDir::cleanPath(path);}
QDBusMessage call(const QString &bus,const QString &path,const QString &interface,const QString &method,const QVariantList &args={}){
    auto message=QDBusMessage::createMethodCall(bus,path,interface,method);message.setAutoStartService(false);message.setArguments(args);
    return QDBusConnection::sessionBus().call(message,QDBus::Block,1500);
}
bool ownBus(const QString &bus){
    const auto reply=call(QStringLiteral("org.freedesktop.DBus"),QStringLiteral("/org/freedesktop/DBus"),QStringLiteral("org.freedesktop.DBus"),QStringLiteral("GetConnectionUnixUser"),{bus});
    bool ok=false;const auto uid=reply.arguments().size()==1?reply.arguments().first().toULongLong(&ok):0;
    return reply.type()==QDBusMessage::ReplyMessage&&ok&&uid==quint64(geteuid());
}
Result run(const QString &program,const QStringList &args){
    QProcess process;process.start(program,args);
    if(!process.waitForStarted(1500))return fail(QStringLiteral("Cannot start %1: %2").arg(program,process.errorString()));
    if(!process.waitForFinished(args.contains(QStringLiteral("stop"))?20000:5000)){process.kill();process.waitForFinished(1000);return fail(QStringLiteral("%1 timed out.").arg(program));}
    const auto out=QString::fromUtf8(process.readAllStandardOutput()).left(131072);
    const auto error=QString::fromUtf8(process.readAllStandardError()).left(8192);
    const bool ok=process.exitStatus()==QProcess::NormalExit&&process.exitCode()==0;
    return {ok,ok?out:(!out.isEmpty()?out:error)};
}
Result nativeSession(const Options &o){
    Options defaults;auto result=InstallManager::resolveOptions({},&defaults);if(!result.ok)return result;
    if(o.dataHome!=defaults.dataHome||o.configHome!=defaults.configHome)return fail(QStringLiteral("Session lifecycle roots must match this user's current XDG directories."));
    const auto type=qEnvironmentVariable("XDG_SESSION_TYPE").toLower();
    if(type!=QStringLiteral("wayland")&&type!=QStringLiteral("x11"))return fail(QStringLiteral("Start installation from the graphical desktop session; files-only staging does not start services."));
    if(!QDBusConnection::sessionBus().isConnected())return fail(QStringLiteral("The current user's session bus is unavailable."));
    if(gnome()){
        const auto shell=QStringLiteral("org.gnome.Shell");
        if(!ownBus(shell))return fail(QStringLiteral("The current user's GNOME Shell is unavailable."));
        const auto reply=call(shell,QStringLiteral("/org/gnome/Shell"),QStringLiteral("org.freedesktop.DBus.Properties"),QStringLiteral("Get"),{QStringLiteral("org.gnome.Shell.Extensions"),QStringLiteral("ShellVersion")});
        QVariant version=reply.arguments().size()==1?reply.arguments().first():QVariant();
        if(version.metaType()==QMetaType::fromType<QDBusVariant>())version=qvariant_cast<QDBusVariant>(version).variant();
        if(reply.type()!=QDBusMessage::ReplyMessage||!QRegularExpression(QStringLiteral("^(4[6-9]|50)(?:\\.|$)")).match(version.toString()).hasMatch())return fail(QStringLiteral("This GNOME session does not expose a supported native bridge API."));
    } else if(type==QStringLiteral("wayland")){
        const auto desktop=qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(QLatin1Char(':'),Qt::SkipEmptyParts);
        bool kde=false;for(const auto &part:desktop)if(part.compare(QStringLiteral("KDE"),Qt::CaseInsensitive)==0||part.compare(QStringLiteral("Plasma"),Qt::CaseInsensitive)==0)kde=true;
        if(!kde)return fail(QStringLiteral("This Wayland desktop has no supported session supervisor."));
    }
    return {true,{}};
}
QJsonObject controlStatus(const Options &o,QString *error){
    bool unavailable=false;
    const auto status=DesktopControl::request("status",*error,&unavailable);
    if(!unavailable)return status;
    error->clear();
    // A refused endpoint can be a stale socket while a child starts or exits.
    // Keep the actual owned process visible until it has really terminated.
    const QDir proc(QStringLiteral("/proc"));
    for(const auto &name:proc.entryList(QDir::Dirs|QDir::NoDotAndDotDot)){
        bool numeric=false;const auto process=name.toLongLong(&numeric);
        if(!numeric||process<=0)continue;
        const QFileInfo directory(proc.filePath(name));
        if(directory.ownerId()!=uint(geteuid()))continue;
        if(QFileInfo(directory.filePath()+QStringLiteral("/exe")).canonicalFilePath()==physical(executable(o)))
            return {{QStringLiteral("running"),true},{QStringLiteral("childRunning"),true},
                    {QStringLiteral("executable"),executable(o)},{QStringLiteral("pid"),process}};
    }
    return {{QStringLiteral("running"),false},{QStringLiteral("childRunning"),false}};
}
QJsonObject nativeInspect(const Options &o,QString *error){
    if(gnome()){
        if(!ownBus(bridgeBus)){
            // Losing the bridge name does not prove its renderer has exited.
            return controlStatus(o,error);
        }
        const auto reply=call(bridgeBus,bridgePath,bridgeBus,QStringLiteral("GetStatus"));
        QJsonParseError parse;const auto bytes=reply.arguments().size()==1?reply.arguments().first().toString().toUtf8():QByteArray();
        const auto document=QJsonDocument::fromJson(bytes,&parse);
        if(reply.type()!=QDBusMessage::ReplyMessage||bytes.size()>65536||parse.error!=QJsonParseError::NoError||!document.isObject()){
            *error=QStringLiteral("The owned GNOME bridge did not provide valid status.");return {};
        }
        auto status=document.object();
        if(status.value(QStringLiteral("executable")).toString().isEmpty()&&QFileInfo::exists(DesktopControl::socketPath())){
            QString controlError;const auto control=DesktopControl::request("status",controlError);
            if(controlError.isEmpty()&&control.value(QStringLiteral("running")).toBool()){
                status.insert(QStringLiteral("executable"),control.value(QStringLiteral("executable")));
                status.insert(QStringLiteral("pid"),control.value(QStringLiteral("pid")));
                status.insert(QStringLiteral("childRunning"),true);
            }
        }
        return status;
    }
    return controlStatus(o,error);
}
Result nativeBridge(const QString &action,const Options &o){
    if(action!=QStringLiteral("Start")&&action!=QStringLiteral("Stop"))return fail(QStringLiteral("Unsupported bridge action."));
    if(action==QStringLiteral("Start")){
        const auto activation=GnomeActivation::activateBridgeOnly(o);if(!activation.ok)return activation;
        if(QJsonDocument::fromJson(activation.message.toUtf8()).object().value(QStringLiteral("pendingLogin")).toBool())return activation;
        for(int i=0;i<20&&!ownBus(bridgeBus);++i)QThread::msleep(100);
    }
    if(!ownBus(bridgeBus))return fail(QStringLiteral("The current user's native GNOME bridge is unavailable."));
    const auto reply=call(bridgeBus,bridgePath,bridgeBus,action);
    return reply.type()==QDBusMessage::ReplyMessage&&reply.arguments().size()==1&&reply.arguments().first().toBool()?Result{true,{}}:fail(QStringLiteral("GNOME rejected the owned renderer action."));
}
Runtime resolved(const Runtime &input,const Options &o){
    Runtime r=input;
    if(!r.checkSession)r.checkSession=nativeSession;
    if(!r.inspect)r.inspect=[o](QString *error){return nativeInspect(o,error);};
    if(!r.systemctl)r.systemctl=[](const QStringList &args){return run(QStringLiteral("systemctl"),QStringList{QStringLiteral("--user")}+args);};
    if(!r.stop)r.stop=[](){QString error;const auto status=DesktopControl::request("stop",error);return error.isEmpty()&&status.value(QStringLiteral("stopping")).toBool()?Result{true,{}}:fail(error);};
    if(!r.bridge)r.bridge=[o](const QString &action){return nativeBridge(action,o);};
    if(!r.wait)r.wait=[](int ms){QThread::msleep(static_cast<unsigned long>(ms));};
    if(!r.revertTaskbar)r.revertTaskbar=[](const Options &o){auto result=gnome()?GnomeActivation::revert(o):PlasmaActivation::revert(o);if(!result.ok)return result;return gnome()?PlasmaActivation::revert(o):GnomeActivation::revert(o);};
    return r;
}
bool occupied(const QJsonObject &s){
    const auto state=s.value(QStringLiteral("state")).toString();
    return s.value(QStringLiteral("running")).toBool()||s.value(QStringLiteral("childRunning")).toBool()||s.value(QStringLiteral("restartPending")).toBool()||s.value(QStringLiteral("wanted")).toBool()||s.value(QStringLiteral("ownedWindows")).toInt()>0||state==QStringLiteral("starting")||state==QStringLiteral("stopping")||state==QStringLiteral("running");
}
qint64 pid(const QJsonValue &value){const double n=value.toDouble(-1);return value.isDouble()&&std::isfinite(n)&&n>0&&std::floor(n)==n&&n<=9007199254740991.0?qint64(n):0;}
Result inspect(const Runtime &r,const Options &o,QJsonObject *status){
    QString error;*status=r.inspect(&error);if(!error.isEmpty())return fail(error);
    if(occupied(*status)&&physical(status->value(QStringLiteral("executable")).toString())!=physical(executable(o)))return fail(QStringLiteral("A different installation owns the running desktop; no process or service was stopped."));
    return {true,{}};
}
struct Unit {bool found=false;QString fragment,source,exec,restart,state; qint64 mainPid=0;};
QString decoded(QString value){
    const auto bytes=value.toUtf8();QByteArray out;
    for(int i=0;i<bytes.size();++i){
        if(bytes[i]=='\\'&&i+3<bytes.size()&&bytes[i+1]=='x'){
            bool ok=false;const int n=bytes.mid(i+2,2).toInt(&ok,16);if(ok){out.append(char(n));i+=3;continue;}
        }
        if(bytes[i]=='\\'&&i+1<bytes.size()&&(bytes[i+1]=='\\'||bytes[i+1]=='"')){out.append(bytes[++i]);continue;}
        out.append(bytes[i]);
    }
    return QString::fromUtf8(out);
}
bool expectedCommand(const QString &text,const Options &o){
    const auto value=decoded(text);const auto path=executable(o);
    return value.count(QStringLiteral("path="))==1
        &&value.contains(QStringLiteral("path=")+path+QStringLiteral(" ; argv[]="))
        &&value.contains(QStringLiteral("argv[]=")+path+QStringLiteral(" --session ;"));
}
bool expectedLegacyCommand(const QString &text,const Options &o){
    if(expectedCommand(text,o))return true;
    const auto value=decoded(text);
    const auto argv=QStringLiteral("argv[]=/usr/bin/env --chdir ")+QDir(o.prefix).filePath(QStringLiteral("bin"))+QStringLiteral(" -- ./desktop-monitor-v2 --session ;");
    return value.count(QStringLiteral("path="))==1&&value.contains(QStringLiteral("path=/usr/bin/env ; "))&&value.contains(argv);
}
Result readUnit(const Runtime &r,const QString &name,Unit *unit){
    *unit=Unit{};
    const auto result=r.systemctl({QStringLiteral("show"),name,QStringLiteral("--property=LoadState,FragmentPath,SourcePath,DropInPaths,ExecStart,MainPID,ActiveState,Restart")});
    QHash<QString,QString> values;
    for(const auto &line:result.message.split(QLatin1Char('\n'))){const int equals=line.indexOf(QLatin1Char('='));if(equals>0)values.insert(line.left(equals),line.mid(equals+1));}
    if(values.value(QStringLiteral("LoadState"))==QStringLiteral("not-found"))return {true,{}};
    if(!result.ok)return fail(QStringLiteral("Cannot inspect session service %1: %2").arg(name,result.message));
    if(values.value(QStringLiteral("LoadState"))!=QStringLiteral("loaded"))return fail(QStringLiteral("The session service is masked, malformed or not loadable."));
    if(!values.value(QStringLiteral("DropInPaths")).trimmed().isEmpty())return fail(QStringLiteral("Session service drop-ins are not owned by this installation; no service was changed."));
    bool ok=false;const auto main=values.value(QStringLiteral("MainPID")).toLongLong(&ok);
    if(!ok||main<0)return fail(QStringLiteral("The session service did not provide a valid MainPID."));
    unit->found=true;unit->mainPid=main;unit->fragment=values.value(QStringLiteral("FragmentPath"));
    unit->source=values.value(QStringLiteral("SourcePath"));unit->exec=values.value(QStringLiteral("ExecStart"));
    unit->state=values.value(QStringLiteral("ActiveState"));unit->restart=values.value(QStringLiteral("Restart"));
    return {true,{}};
}
Result dedicatedUnit(const Runtime &r,const Options &o,Unit *unit){
    auto result=readUnit(r,InstallManager::serviceName(),unit);if(!result.ok||!unit->found)return result;
    if(physical(unit->fragment)!=physical(InstallManager::servicePath(o.configHome))||!expectedCommand(unit->exec,o)||unit->restart!=QStringLiteral("always"))
        return fail(QStringLiteral("The loaded session service has a foreign path, overridden command or restart policy; no service was changed."));
    return {true,{}};
}
Result generatedUnit(const Runtime &r,const Options &o,qint64 ownerPid,Unit *unit){
    auto result=readUnit(r,legacyUnit,unit);if(!result.ok||!unit->found)return result;
    if(physical(unit->source)!=physical(InstallManager::launcherPath(o.configHome))||!expectedLegacyCommand(unit->exec,o)
       ||unit->restart!=QStringLiteral("no")||(unit->mainPid>0&&unit->mainPid!=ownerPid))
        return fail(QStringLiteral("The generated login service is not the verified same-prefix renderer; it was not stopped."));
    return {true,{}};
}
bool stopped(const QJsonObject &s){
    const auto state=s.value(QStringLiteral("state")).toString();
    return !occupied(s)&&state!=QStringLiteral("stopping")&&state!=QStringLiteral("starting")&&state!=QStringLiteral("running")&&s.value(QStringLiteral("ownedWindows")).toInt()==0;
}
bool oldProcessAlive(qint64 process,const Options &o){
    return process>0&&QFileInfo(QStringLiteral("/proc/%1/exe").arg(process)).canonicalFilePath()==physical(executable(o));
}
Result waitStopped(const Runtime &r,const Options &o,qint64 before){
    QElapsedTimer elapsed;elapsed.start();
    for(int i=0;i<80&&elapsed.elapsed()<8000;++i){
        QString error;const auto status=r.inspect(&error);if(!error.isEmpty())return fail(error);
        const auto reported=status.value(QStringLiteral("executable")).toString();
        if(occupied(status)&&!reported.isEmpty()&&physical(reported)!=physical(executable(o)))return fail(QStringLiteral("The renderer changed installation while stopping; files were preserved."));
        if(stopped(status)&&!oldProcessAlive(before,o))return {true,{}};
        r.wait(100);
    }
    return fail(QStringLiteral("The owned renderer has not stopped; installed files were preserved."));
}
Result waitReady(const Runtime &r,const Options &o,bool dedicated){
    QElapsedTimer elapsed;elapsed.start();
    for(int i=0;i<80&&elapsed.elapsed()<8000;++i){
        QJsonObject status;auto result=inspect(r,o,&status);if(!result.ok)return result;
        bool ready=status.value(QStringLiteral("running")).toBool()&&physical(status.value(QStringLiteral("executable")).toString())==physical(executable(o));
        if(gnome())ready=ready&&status.value(QStringLiteral("ownedWindows")).toInt()>0;
        else ready=ready&&status.value(QStringLiteral("surfaceVisible")).toBool()&&status.value(QStringLiteral("desktopSurface")).toBool()&&!status.value(QStringLiteral("normalWindowFallback")).toBool();
        if(ready&&dedicated){
            Unit unit;result=dedicatedUnit(r,o,&unit);if(!result.ok)return result;
            ready=unit.found&&unit.mainPid>0&&unit.mainPid==pid(status.value(QStringLiteral("pid")));
        }
        if(ready)return {true,QStringLiteral("The installed desktop HUD is running and visible.")};
        r.wait(100);
    }
    return fail(QStringLiteral("The session start was accepted, but the owned native desktop surface is not ready. Installation files and login autostart were retained."));
}
Result restoreFailure(const Result &failure,const Options &options,const Pause &paused,const Runtime &runtime){
    if(!paused.restart)return failure;
    const auto restored=resume(options,paused,runtime);
    return restored.ok?failure:fail(failure.message+QStringLiteral("\nAutomatic session restoration also failed: ")+restored.message);
}
} // namespace

Result pause(const Options &options,Pause *paused,const Runtime &input){
    if(!paused)return fail(QStringLiteral("Missing session pause token."));
    *paused=Pause{};Options paths;auto result=InstallManager::resolveOptions(options,&paths);if(!result.ok)return result;
    const Runtime r=resolved(input,paths);
    const auto manifest=QFileInfo(InstallManager::manifestPath(paths.prefix));
    if(!manifest.exists()&&!manifest.isSymbolicLink()){
        QJsonObject status;result=inspect(r,paths,&status);if(!result.ok)return result;
        return !occupied(status)?Result{true,{}}:fail(QStringLiteral("A renderer is running without this installation's ownership manifest; nothing was stopped."));
    }
    bool ownedService=false;result=InstallManager::verifyRuntimeInstallation(paths,&paths,&ownedService);if(!result.ok)return result;
    QJsonObject status;result=inspect(r,paths,&status);if(!result.ok)return result;
    Unit dedicated;
    if(ownedService){result=dedicatedUnit(r,paths,&dedicated);if(!result.ok)return result;}
    const auto before=pid(status.value(QStringLiteral("pid")));
    const bool dedicatedActive=dedicated.mainPid>0||dedicated.state==QStringLiteral("active")||dedicated.state==QStringLiteral("activating")||dedicated.state==QStringLiteral("deactivating")||dedicated.state==QStringLiteral("reloading");
    Unit generated;
    const bool legacyRenderer=!gnome()&&occupied(status)&&(!dedicatedActive||before!=dedicated.mainPid);
    if(legacyRenderer){result=generatedUnit(r,paths,before,&generated);if(!result.ok)return result;}
    paused->restart=occupied(status)||dedicatedActive;
    if(dedicated.found){result=r.systemctl({QStringLiteral("stop"),InstallManager::serviceName()});if(!result.ok)return result;}
    if(legacyRenderer&&generated.found&&generated.mainPid>0){result=r.systemctl({QStringLiteral("stop"),legacyUnit});if(!result.ok)return result;}
    QJsonObject current;result=inspect(r,paths,&current);if(!result.ok)return result;
    if(occupied(current)){
        const auto currentPid=pid(current.value(QStringLiteral("pid")));
        if(before>0&&currentPid>0&&before!=currentPid)return fail(QStringLiteral("The renderer changed while stopping; no replacement process was stopped."));
        result=gnome()?r.bridge(QStringLiteral("Stop")):r.stop();if(!result.ok)return result;
    }
    return waitStopped(r,paths,before>0?before:dedicated.mainPid);
}
Result start(const Options &options,const Runtime &input){
    Options paths;bool ownedService=false;
    auto result=InstallManager::verifyRuntimeInstallation(options,&paths,&ownedService);if(!result.ok)return result;
    const Runtime r=resolved(input,paths);result=r.checkSession(paths);if(!result.ok)return result;
    Unit unit;if(ownedService){result=dedicatedUnit(r,paths,&unit);if(!result.ok)return result;}
    QJsonObject status;result=inspect(r,paths,&status);if(!result.ok)return result;
    if(gnome()){
        if(unit.mainPid>0||unit.state==QStringLiteral("active")||unit.state==QStringLiteral("activating")){
            Pause old;result=pause(paths,&old,r);if(!result.ok)return result;
        }
        result=r.bridge(QStringLiteral("Start"));if(!result.ok)return result;
        if(QJsonDocument::fromJson(result.message.toUtf8()).object().value(QStringLiteral("pendingLogin")).toBool())return result;
        return waitReady(r,paths,false);
    }
    if(!ownedService)return fail(QStringLiteral("Install the current managed session files before starting this legacy checkout."));
    if(status.value(QStringLiteral("running")).toBool()&&unit.mainPid>0&&unit.mainPid==pid(status.value(QStringLiteral("pid"))))return waitReady(r,paths,true);
    Pause old;result=pause(paths,&old,r);if(!result.ok)return result;
    QStringList imports{QStringLiteral("import-environment")};
    for(const auto &name:{"DISPLAY","WAYLAND_DISPLAY","XAUTHORITY","XDG_SESSION_TYPE","XDG_CURRENT_DESKTOP","DBUS_SESSION_BUS_ADDRESS","XDG_RUNTIME_DIR"})
        if(qEnvironmentVariableIsSet(name))imports.append(QString::fromLatin1(name));
    if(imports.size()>1){result=r.systemctl(imports);if(!result.ok)return result;}
    result=r.systemctl({QStringLiteral("daemon-reload")});if(!result.ok)return result;
    result=r.systemctl({QStringLiteral("start"),InstallManager::serviceName()});if(!result.ok)return result;
    return waitReady(r,paths,true);
}
Result resume(const Options &options,const Pause &paused,const Runtime &input){
    if(!paused.restart)return {true,{}};
    Options paths;bool ownedService=false;auto result=InstallManager::verifyRuntimeInstallation(options,&paths,&ownedService);if(!result.ok)return result;
    if(ownedService||gnome())return start(paths,input);
    const Runtime r=resolved(input,paths);result=r.checkSession(paths);if(!result.ok)return result;
    Unit generated;result=generatedUnit(r,paths,0,&generated);if(!result.ok)return result;
    if(!generated.found)return fail(QStringLiteral("The legacy session has no owned generated login service to resume; files were restored but the old renderer could not be restarted automatically."));
    result=r.systemctl({QStringLiteral("start"),legacyUnit});if(!result.ok)return result;
    return waitReady(r,paths,false);
}
Result install(const QString &stagedTree,const Options &options,const Runtime &input){
    Pause paused;
    const auto result=InstallManager::install(stagedTree,options,[&](){
        Options paths;auto ready=InstallManager::resolveOptions(options,&paths);if(!ready.ok)return ready;
        const Runtime r=resolved(input,paths);ready=r.checkSession(paths);if(!ready.ok)return ready;
        return pause(paths,&paused,r);
    });
    return result.ok?result:restoreFailure(result,options,paused,input);
}
Result uninstall(const Options &options,const Runtime &input){
    Options paths;auto result=InstallManager::verifyRuntimeInstallation(options,&paths);if(!result.ok)return result;
    const Runtime r=resolved(input,paths);Pause paused;result=pause(paths,&paused,r);
    if(!result.ok)return restoreFailure(result,paths,paused,r);
    result=r.revertTaskbar(paths);
    if(result.ok)result=InstallManager::uninstall(paths);
    if(!result.ok)return restoreFailure(result,paths,paused,r);
    const auto reload=r.systemctl({QStringLiteral("daemon-reload")});
    return reload.ok?result:fail(result.message+QStringLiteral("\nFiles were removed, but reloading the user service manager failed: ")+reload.message);
}
} // namespace SessionLifecycle
