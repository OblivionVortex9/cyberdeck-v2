#include <QCoreApplication>
#include <QFile>
#include <QJSEngine>
#include <QJSValue>
#include <QRegularExpression>
#include <QTest>

namespace {
QString source()
{
    QFile file(QStringLiteral(MONITOR_SOURCE_DIR "/integrations/gnome/cyberdeck-v2@desktopmonitor.local/extension.js"));
    if (!file.open(QIODevice::ReadOnly)) return {};
    QString text = QString::fromUtf8(file.readAll());
    text.remove(QRegularExpression(QStringLiteral("^import .*;\\n"), QRegularExpression::MultilineOption));
    text.replace(QStringLiteral("export default class"), QStringLiteral("class"));
    return text + QStringLiteral("\nglobalThis.Bridge = CyberdeckV2Gnome;\n");
}

const char *fixture = R"JS(
var fixture = {legacy:true, config:'{"executable":"/test/portable prefix/bin/desktop-monitor-v2"}',
    executable:true, spawnCount:0, sources:{}, nextId:1, exported:false, owned:false,
    workarea:{x:100,y:40,width:1400,height:900}, actors:[], child:null};
function Emitter() { this.handlers = {}; this.next = 1; }
Emitter.prototype.connect = function(name, callback) { var id=this.next++; this.handlers[id]=[name,callback]; return id; };
Emitter.prototype.disconnect = function(id) { delete this.handlers[id]; };
Emitter.prototype.emit = function(name) { var self=this,args=[this].concat(Array.prototype.slice.call(arguments,1));Object.keys(this.handlers).forEach(function(id){var h=self.handlers[id];if(h&&h[0]===name)h[1].apply(null,args);}); };
function FakeWindow(owned, appId) { Emitter.call(this); this.owned=owned; this.appId=appId; this.type=0;
    this.skip=false; this.deleted=0; this.moves=[]; }
FakeWindow.prototype=Object.create(Emitter.prototype);
FakeWindow.prototype.get_client_type=function(){return 1;};
FakeWindow.prototype.get_wm_class=function(){return this.appId;};
FakeWindow.prototype.get_window_type=function(){return this.type;};
FakeWindow.prototype.is_skip_taskbar=function(){return this.skip;};
FakeWindow.prototype.move_resize_frame=function(user,x,y,w,h){this.moves.push([user,x,y,w,h]);};
FakeWindow.prototype.delete=function(){++this.deleted;};
function Child(){this.signals=[];this.success=true;}
Child.prototype.wait_async=function(cancel,callback){this.callback=callback;};
Child.prototype.wait_finish=function(){};
Child.prototype.get_successful=function(){return this.success;};
Child.prototype.get_identifier=function(){return '4242';};
Child.prototype.send_signal=function(signal){this.signals.push(signal);};
function Client(){this.child=new Child();fixture.child=this.child;}
Client.prototype.owns_window=function(window){return window.owned;};
function prepare(legacy){
    fixture.legacy=legacy;
    if(legacy){
        Client.new=function(context,launcher){fixture.launcher=launcher;return new Client();};
        delete Client.new_subprocess;
        delete Client.prototype.get_subprocess;
        Client.prototype.spawnv=function(display,argv){if(fixture.spawnThrows)throw new Error('Transient spawn failure');fixture.argv=argv;++fixture.spawnCount;return this.child;};
        Client.prototype.make_desktop=function(window){window.type=2;window.skip=true;};
        Client.prototype.hide_from_window_list=function(window){window.skip=true;};
        delete FakeWindow.prototype.set_type;
        delete FakeWindow.prototype.hide_from_window_list;
    }else{
        delete Client.new;
        delete Client.prototype.spawnv;
        delete Client.prototype.make_desktop;
        delete Client.prototype.hide_from_window_list;
        Client.new_subprocess=function(context,launcher,argv){if(fixture.spawnThrows)throw new Error('Transient spawn failure');fixture.launcher=launcher;fixture.argv=argv;++fixture.spawnCount;return new Client();};
        Client.prototype.get_subprocess=function(){return this.child;};
        FakeWindow.prototype.set_type=function(type){this.type=type;this.skip=type===2;};
        FakeWindow.prototype.hide_from_window_list=function(){this.skip=true;};
    }
}
var Meta={WaylandClient:Client,Window:FakeWindow,WindowType:{NORMAL:0,DESKTOP:2},WindowClientType:{WAYLAND:1},
    is_wayland_compositor:function(){return true;}};
var Main={layoutManager:new Emitter()};
Main.extensionManager={lookup:function(){return fixture.selfExtension||null;}};
Main.layoutManager.uiGroup=new Emitter();
Main.layoutManager.primaryMonitor={index:0};
Main.layoutManager.getWorkAreaForMonitor=function(index){fixture.requestedMonitor=index;return fixture.workarea;};
var global=new Emitter();Object.assign(global,{display:new Emitter(),window_manager:new Emitter(),workspace_manager:new Emitter(),context:{},
    get_current_time:function(){return 1;},get_window_actors:function(){return fixture.actors;}});
var GLib={PRIORITY_DEFAULT_IDLE:0,PRIORITY_DEFAULT:0,SOURCE_REMOVE:false,
    build_filenamev:function(parts){return parts.join('/');},path_is_absolute:function(path){return path[0]==='/';},
    idle_add:function(priority,callback){var id=fixture.nextId++;fixture.sources[id]={callback:callback,delay:0};return id;},
    timeout_add:function(priority,delay,callback){var id=fixture.nextId++;fixture.sources[id]={callback:callback,delay:delay};return id;},
    source_remove:function(id){delete fixture.sources[id];}};
var Gio={DBus:{session:{}},BusNameOwnerFlags:{NONE:0},SubprocessFlags:{NONE:0},
    FileQueryInfoFlags:{NOFOLLOW_SYMLINKS:1},FileType:{REGULAR:1},
    DBusExportedObject:{wrapJSObject:function(){return {export:function(){fixture.exported=true;},unexport:function(){fixture.exported=false;}};}},
    bus_own_name_on_connection:function(connection,name,flags,acquired,lost){fixture.owned=true;fixture.nameLost=lost;acquired();return 7;},bus_unown_name:function(){fixture.owned=false;},
    Cancellable:function(){this.cancel=function(){};},
    SubprocessLauncher:function(){this.env={};this.setenv=function(name,value){this.env[name]=value;};},
    File:{new_for_path:function(path){return {
        query_info:function(){return {get_file_type:function(){return 1;},get_is_symlink:function(){return false;},
            get_size:function(){return 100;},get_attribute_boolean:function(){return fixture.executable;}};},
        load_contents:function(){return [true,fixture.config];}};}}};
var TextDecoder=function(){this.decode=function(text){return text;};};
class Extension { constructor(){this.path='/test/extension';} }
globalThis.Extension=Extension;
fixture.taskbars=[];
class TaskbarController {
    constructor(path){this.path=path;this.enables=0;this.disables=0;this.reloads=0;fixture.taskbars.push(this);}
    enable(){++this.enables;}
    disable(temporary){++this.disables;this.temporary=temporary===true;}
    reload(){++this.reloads;return true;}
    getStatus(){return {apiVersion:1,state:'disabled',prefEnabled:false,enabled:false,actorCount:0};}
}
globalThis.TaskbarController=TaskbarController;
function runSource(id){var entry=fixture.sources[id];delete fixture.sources[id];if(entry)entry.callback();}
)JS";

void initialise(QJSEngine &engine, bool legacy)
{
    engine.globalObject().setProperty(QStringLiteral("globalThis"), engine.globalObject());
    QJSValue result = engine.evaluate(QString::fromLatin1(fixture));
    QVERIFY2(!result.isError(), qPrintable(result.toString()));
    result = engine.evaluate(source(), QStringLiteral("extension.js"));
    QVERIFY2(!result.isError(), qPrintable(result.toString()));
    result = engine.evaluate(QStringLiteral("prepare(%1); var bridge=new Bridge(); bridge.enable();")
                                 .arg(legacy ? QStringLiteral("true") : QStringLiteral("false")));
    QVERIFY2(!result.isError(), qPrintable(result.toString()));
}

bool check(QJSEngine &engine, const QString &expression)
{
    const QJSValue result = engine.evaluate(expression);
    if (result.isError()) qWarning().noquote() << result.toString();
    return !result.isError() && result.toBool();
}
} // namespace

class GnomeBridgeTest final : public QObject {
    Q_OBJECT
private slots:
    void nativeOwnershipAndPlacement_data()
    {
        QTest::addColumn<bool>("legacy");
        QTest::newRow("gnome46-48") << true;
        QTest::newRow("gnome49-50") << false;
    }
    void nativeOwnershipAndPlacement()
    {
        QFETCH(bool, legacy);
        QJSEngine engine;
        initialise(engine, legacy);
        QVERIFY(check(engine, "bridge.Start() && fixture.spawnCount===1 && bridge.Start() && fixture.spawnCount===1"));
        QVERIFY(check(engine, "fixture.argv.length===2 && fixture.argv[0]==='/test/portable prefix/bin/desktop-monitor-v2' && fixture.argv[1]==='--gnome-shell'"));
        QVERIFY(check(engine, "fixture.launcher.env.QT_QPA_PLATFORM==='wayland' && fixture.launcher.env.QT_WAYLAND_SHELL_INTEGRATION==='xdg-shell'"));
        QVERIFY(check(engine, "var foreign=new FakeWindow(false,'org.desktopmonitor.DesktopMonitorV2'); bridge._consider(foreign); foreign.type===0 && foreign.moves.length===0"));
        QVERIFY(check(engine, "var other=new FakeWindow(true,'other.application'); bridge._consider(other); other.type===0 && other.moves.length===0"));
        QVERIFY(check(engine, "var own=new FakeWindow(true,'org.desktopmonitor.DesktopMonitorV2'); bridge._consider(own); own.type===2 && own.skip && own.moves.length===1"));
        QVERIFY(check(engine, "JSON.stringify(own.moves[0])==='[false,100,40,1400,900]' && JSON.parse(bridge.GetStatus()).running"));
        QVERIFY(check(engine, "fixture.workarea={x:1600,y:0,width:1000,height:960}; Main.layoutManager.primaryMonitor.index=1; bridge._queuePlacement(); runSource(bridge._placementId); own.moves.length===2 && fixture.requestedMonitor===1 && foreign.moves.length===0"));
        QVERIFY(check(engine, "bridge.Stop() && own.deleted===1 && foreign.deleted===0 && other.deleted===0"));
        QVERIFY(check(engine, "runSource(bridge._stopId); fixture.child.signals.length===1 && fixture.child.signals[0]===15"));
        QVERIFY(check(engine, "fixture.child.callback(fixture.child,{}); JSON.parse(bridge.GetStatus()).state==='stopped'"));
        QVERIFY(check(engine, "bridge.disable(); !fixture.exported && !fixture.owned && Object.keys(fixture.sources).length===0 && Object.keys(global.display.handlers).length===0"));
    }
    void taskbarLifecycleDelegationKeepsRendererOwnershipChecks()
    {
        QJSEngine engine; initialise(engine, true);
        QVERIFY(check(engine, "bridge.enable();fixture.taskbars.length===1&&fixture.taskbars[0].path==='/test/extension'&&fixture.taskbars[0].enables===1"));
        QVERIFY(check(engine, "bridge.Start();var own=new FakeWindow(true,'org.desktopmonitor.DesktopMonitorV2');var foreign=new FakeWindow(false,'org.desktopmonitor.DesktopMonitorV2');bridge._consider(own);bridge._consider(foreign);bridge.ReloadTaskbar()&&fixture.taskbars[0].reloads===1&&fixture.spawnCount===1"));
        QVERIFY(check(engine, "JSON.parse(bridge.GetStatus()).taskbar.apiVersion===1&&own.type===2&&foreign.type===0&&foreign.moves.length===0"));
        QVERIFY(check(engine, "bridge.disable();fixture.taskbars[0].disables===1&&own.deleted===1&&foreign.deleted===0&&Object.keys(fixture.sources).length===0&&!fixture.owned&&!fixture.exported"));
        QVERIFY(check(engine, "!bridge.ReloadTaskbar()&&JSON.parse(bridge.GetStatus()).taskbar===null"));
    }
    void temporaryExtensionRebaseKeepsTheOwnedRendererAndControlService()
    {
        QJSEngine engine; initialise(engine, true);
        QVERIFY(check(engine, "bridge.Start();var own=new FakeWindow(true,'org.desktopmonitor.DesktopMonitorV2');bridge._consider(own);var process=fixture.child,taskbar=fixture.taskbars[0];fixture.selfExtension={enabled:true,state:1};bridge.disable();bridge._enabled&&fixture.owned&&fixture.exported&&fixture.child===process&&process.signals.length===0&&own.deleted===0&&taskbar.temporary"));
        QVERIFY(check(engine, "bridge.enable();fixture.taskbars.length===1&&taskbar.enables===2&&fixture.spawnCount===1&&bridge._process===process&&JSON.parse(bridge.GetStatus()).running"));
        QVERIFY(check(engine, "fixture.selfExtension={enabled:false,state:3};bridge.disable();own.deleted===1&&process.signals.length===1&&!fixture.owned&&!fixture.exported&&Object.keys(fixture.sources).length===0&&!taskbar.temporary"));
    }
    void shellShutdownStopsOnlyTheOwnedChildWithoutWindowOperations_data()
    {
        QTest::addColumn<bool>("uiGroupFirst");QTest::newRow("ui-group")<<true;QTest::newRow("global-fallback")<<false;
    }
    void shellShutdownStopsOnlyTheOwnedChildWithoutWindowOperations()
    {
        QFETCH(bool,uiGroupFirst);QJSEngine engine;initialise(engine,true);
        QVERIFY(check(engine,"var initial=fixture.sources[bridge._initialId].callback;bridge.Start();var own=new FakeWindow(true,'org.desktopmonitor.DesktopMonitorV2'),foreign=new FakeWindow(false,'org.desktopmonitor.DesktopMonitorV2');bridge._consider(own);bridge._consider(foreign);var process=fixture.child,moves=own.moves.length;bridge._queuePlacement();var stale=fixture.sources[bridge._placementId].callback;true"));
        QVERIFY(check(engine,uiGroupFirst?"Main.layoutManager.uiGroup.emit('destroy');true":"global.emit('shutdown');true"));
        QVERIFY(check(engine,"stale();initial();global.emit('shutdown');bridge.disable();bridge.enable();!bridge._enabled&&bridge._process===null&&fixture.spawnCount===1&&process.signals.length===1&&process.signals[0]===15&&own.deleted===0&&foreign.deleted===0&&own.moves.length===moves&&!fixture.owned&&!fixture.exported&&Object.keys(fixture.sources).length===0&&Object.keys(global.handlers).length===0&&Object.keys(Main.layoutManager.uiGroup.handlers).length===0"));
    }
    void unsupportedCapabilitiesNeverSpawn()
    {
        QJSEngine engine;
        initialise(engine, true);
        QVERIFY(check(engine, "delete Client.prototype.make_desktop; !bridge.Start() && fixture.spawnCount===0 && JSON.parse(bridge.GetStatus()).state==='error' && !JSON.parse(bridge.GetStatus()).wanted && !JSON.parse(bridge.GetStatus()).restartPending"));
        QVERIFY(check(engine, "bridge.disable(); Object.keys(fixture.sources).length===0"));
    }
    void invalidConfigurationNeverSpawns()
    {
        QJSEngine engine;
        initialise(engine, true);
        QVERIFY(check(engine, "fixture.config='{\"executable\":\"relative/path\"}'; !bridge.Start() && fixture.spawnCount===0"));
        QVERIFY(check(engine, "fixture.config='{\"executable\":\"/absolute/app\",\"args\":\"injected\"}'; !bridge.Start() && fixture.spawnCount===0"));
        QVERIFY(check(engine, "bridge.disable(); Object.keys(fixture.sources).length===0"));
    }
    void missingPrimaryWaitsWithoutRestartLoop()
    {
        QJSEngine engine;
        initialise(engine, true);
        QVERIFY(check(engine, "Main.layoutManager.primaryMonitor=null; !bridge.Start() && fixture.spawnCount===0 && JSON.parse(bridge.GetStatus()).state==='waiting-for-display'"));
        QVERIFY(check(engine, "Main.layoutManager.primaryMonitor={index:0}; bridge._queuePlacement(); runSource(bridge._placementId); fixture.spawnCount===1"));
        QVERIFY(check(engine, "bridge.disable(); Object.keys(fixture.sources).length===0"));
    }
    void startupTimeoutStopsOnlySpawnedProcess()
    {
        QJSEngine engine;
        initialise(engine, true);
        QVERIFY(check(engine, "bridge.Start(); runSource(bridge._startupId); JSON.parse(bridge.GetStatus()).state==='error' && fixture.spawnCount===1"));
        QVERIFY(check(engine, "runSource(bridge._stopId); fixture.child.signals.length===1 && fixture.child.signals[0]===15"));
        QVERIFY(check(engine, "bridge.disable(); Object.keys(fixture.sources).length===0"));
    }
    void unexpectedChildExitRestarts_data()
    {
        QTest::addColumn<bool>("legacy");QTest::addColumn<bool>("successful");
        QTest::newRow("46-48-clean")<<true<<true;QTest::newRow("46-48-crash")<<true<<false;
        QTest::newRow("49-50-clean")<<false<<true;QTest::newRow("49-50-crash")<<false<<false;
    }
    void unexpectedChildExitRestarts()
    {
        QFETCH(bool,legacy);QFETCH(bool,successful);QJSEngine engine;initialise(engine,legacy);
        engine.globalObject().setProperty("exitSuccessful",successful);
        QVERIFY(check(engine,"bridge.Start();var own=new FakeWindow(true,'org.desktopmonitor.DesktopMonitorV2');bridge._consider(own);var old=fixture.child;old.success=exitSuccessful;old.callback(old,{});var status=JSON.parse(bridge.GetStatus());status.wanted&&!status.childRunning&&status.restartPending&&status.restartAttempt===1&&status.restartDelayMs===1000&&status.state==='restarting'&&fixture.spawnCount===1&&bridge._stableId===0"));
        QVERIFY(check(engine,"runSource(bridge._restartId);fixture.spawnCount===2&&bridge._process!==old&&!JSON.parse(bridge.GetStatus()).restartPending"));
        QVERIFY(check(engine,"var current=bridge._process;old.callback(old,{});bridge._process===current&&fixture.spawnCount===2"));
        QVERIFY(check(engine,"var status=JSON.parse(bridge.GetStatus());status.executable==='/test/portable prefix/bin/desktop-monitor-v2'&&status.pid===4242&&status.childRunning"));
        QVERIFY(check(engine,"bridge.disable();Object.keys(fixture.sources).length===0"));
    }
    void retriesBackOffAndResetOnlyAfterStableRunning_data()
    {
        QTest::addColumn<bool>("legacy");QTest::newRow("46-48")<<true;QTest::newRow("49-50")<<false;
    }
    void retriesBackOffAndResetOnlyAfterStableRunning()
    {
        QFETCH(bool,legacy);QJSEngine engine;initialise(engine,legacy);
        QVERIFY(check(engine,"bridge.Start();var delays=[1000,2000,4000,8000,16000,30000,30000],bounded=true;for(var i=0;i<delays.length;++i){var child=fixture.child;child.success=false;child.callback(child,{});bounded=bounded&&fixture.sources[bridge._restartId].delay===delays[i];runSource(bridge._restartId);}bounded&&fixture.spawnCount===8&&bridge._restartAttempt===7"));
        QVERIFY(check(engine,"var own=new FakeWindow(true,'org.desktopmonitor.DesktopMonitorV2');bridge._consider(own);bridge._restartAttempt===7&&fixture.sources[bridge._stableId].delay===30000"));
        QVERIFY(check(engine,"runSource(bridge._stableId);bridge._restartAttempt===0"));
        QVERIFY(check(engine,"var child=fixture.child;child.callback(child,{});JSON.parse(bridge.GetStatus()).restartDelayMs===1000"));
        QVERIFY(check(engine,"bridge.disable();Object.keys(fixture.sources).length===0"));
    }
    void stopCancelsInitialAndPendingRestartsWithoutResurrection()
    {
        QJSEngine engine;initialise(engine,true);
        QVERIFY(check(engine,"var initial=fixture.sources[bridge._initialId].callback;bridge.Stop();initial();fixture.spawnCount===0&&!JSON.parse(bridge.GetStatus()).wanted&&Object.keys(fixture.sources).length===0"));
        QVERIFY(check(engine,"bridge.Start();var child=fixture.child;child.callback(child,{});var retry=fixture.sources[bridge._restartId].callback;bridge.Stop();retry();child.callback(child,{});fixture.spawnCount===1&&!JSON.parse(bridge.GetStatus()).wanted&&!JSON.parse(bridge.GetStatus()).restartPending&&!JSON.parse(bridge.GetStatus()).childRunning&&JSON.parse(bridge.GetStatus()).state==='stopped'&&Object.keys(fixture.sources).length===0"));
        QVERIFY(check(engine,"bridge.disable();Object.keys(fixture.sources).length===0"));
    }
    void administrativeStopWaitsForTheChildAndNeverRestarts()
    {
        QJSEngine engine;initialise(engine,false);
        QVERIFY(check(engine,"bridge.Start();var child=fixture.child;bridge.Stop();var status=JSON.parse(bridge.GetStatus());!status.wanted&&status.childRunning&&!status.restartPending"));
        QVERIFY(check(engine,"runSource(bridge._stopId);child.signals.length===1&&child.signals[0]===15"));
        QVERIFY(check(engine,"child.success=false;child.callback(child,{});!JSON.parse(bridge.GetStatus()).childRunning&&!JSON.parse(bridge.GetStatus()).restartPending&&JSON.parse(bridge.GetStatus()).pid===null&&Object.keys(fixture.sources).length===0"));
        QVERIFY(check(engine,"bridge.disable();Object.keys(fixture.sources).length===0"));
    }
    void explicitStartSupersedesAQueuedRetry()
    {
        QJSEngine engine;initialise(engine,true);
        QVERIFY(check(engine,"bridge.Start();var child=fixture.child;child.callback(child,{});var stale=fixture.sources[bridge._restartId].callback;bridge.Start();var current=fixture.child;stale();fixture.spawnCount===2&&bridge._process===current&&!JSON.parse(bridge.GetStatus()).restartPending"));
        QVERIFY(check(engine,"bridge.disable();Object.keys(fixture.sources).length===0"));
    }
    void lifecycleCancellationIgnoresPendingCallbacks_data()
    {
        QTest::addColumn<QString>("operation");QTest::newRow("disable")<<QString("bridge.disable()");
        QTest::newRow("shutdown")<<QString("global.emit('shutdown')");
        QTest::newRow("ui-group")<<QString("Main.layoutManager.uiGroup.emit('destroy')");
    }
    void lifecycleCancellationIgnoresPendingCallbacks()
    {
        QFETCH(QString,operation);QJSEngine engine;initialise(engine,true);
        QVERIFY(check(engine,"bridge.Start();var child=fixture.child;child.callback(child,{});var stale=fixture.sources[bridge._restartId].callback;true"));
        QVERIFY(check(engine,operation+";stale();child.callback(child,{});fixture.spawnCount===1&&!bridge._enabled&&!JSON.parse(bridge.GetStatus()).wanted&&!JSON.parse(bridge.GetStatus()).restartPending&&Object.keys(fixture.sources).length===0"));
    }
    void temporaryRebasePreservesSupervisionIntent()
    {
        QJSEngine engine;initialise(engine,true);
        QVERIFY(check(engine,"bridge.Start();var child=fixture.child;child.callback(child,{});var retry=bridge._restartId;fixture.selfExtension={enabled:true,state:1};bridge.disable();bridge.enable();bridge._enabled&&bridge._wanted&&bridge._restartId===retry"));
        QVERIFY(check(engine,"runSource(retry);fixture.spawnCount===2&&bridge._process!==child"));
        QVERIFY(check(engine,"fixture.selfExtension={enabled:false,state:3};bridge.disable();Object.keys(fixture.sources).length===0"));
    }
    void transientSpawnFailuresUseBoundedRetry_data()
    {
        QTest::addColumn<bool>("legacy");QTest::newRow("46-48")<<true;QTest::newRow("49-50")<<false;
    }
    void transientSpawnFailuresUseBoundedRetry()
    {
        QFETCH(bool,legacy);QJSEngine engine;initialise(engine,legacy);
        QVERIFY(check(engine,"fixture.spawnThrows=true;!bridge.Start()&&fixture.spawnCount===0&&JSON.parse(bridge.GetStatus()).wanted&&JSON.parse(bridge.GetStatus()).restartDelayMs===1000"));
        QVERIFY(check(engine,"runSource(bridge._restartId);fixture.spawnCount===0&&JSON.parse(bridge.GetStatus()).restartDelayMs===2000"));
        QVERIFY(check(engine,"fixture.spawnThrows=false;runSource(bridge._restartId);fixture.spawnCount===1&&JSON.parse(bridge.GetStatus()).childRunning"));
        QVERIFY(check(engine,"bridge.disable();Object.keys(fixture.sources).length===0"));
    }
    void startupTimeoutRetriesAfterTheOwnedChildExits()
    {
        QJSEngine engine;initialise(engine,true);
        QVERIFY(check(engine,"bridge.Start();var child=fixture.child;runSource(bridge._startupId);bridge._wanted&&JSON.parse(bridge.GetStatus()).childRunning&&!JSON.parse(bridge.GetStatus()).restartPending"));
        QVERIFY(check(engine,"runSource(bridge._stopId);child.callback(child,{});JSON.parse(bridge.GetStatus()).restartDelayMs===1000&&JSON.parse(bridge.GetStatus()).error.indexOf('five seconds')!==-1"));
        QVERIFY(check(engine,"runSource(bridge._restartId);fixture.spawnCount===2"));
        QVERIFY(check(engine,"bridge.disable();Object.keys(fixture.sources).length===0"));
    }
    void staleStabilityCallbackCannotResetANewerRetry()
    {
        QJSEngine engine;initialise(engine,true);
        QVERIFY(check(engine,"bridge.Start();var own=new FakeWindow(true,'org.desktopmonitor.DesktopMonitorV2');bridge._consider(own);var stable=fixture.sources[bridge._stableId].callback,child=fixture.child;child.callback(child,{});stable();bridge._restartAttempt===1&&JSON.parse(bridge.GetStatus()).restartDelayMs===1000"));
        QVERIFY(check(engine,"bridge.disable();Object.keys(fixture.sources).length===0"));
    }
    void losingControlNameCancelsSupervision()
    {
        QJSEngine engine;initialise(engine,true);
        QVERIFY(check(engine,"bridge.Start();var child=fixture.child;child.callback(child,{});var stale=fixture.sources[bridge._restartId].callback;fixture.nameLost();stale();!JSON.parse(bridge.GetStatus()).wanted&&!JSON.parse(bridge.GetStatus()).restartPending&&fixture.spawnCount===1"));
        QVERIFY(check(engine,"bridge.disable();Object.keys(fixture.sources).length===0"));
    }
    void lostControlNameCannotAutostart()
    {
        QJSEngine engine;
        initialise(engine, true);
        QVERIFY(check(engine, "fixture.nameLost(); fixture.spawnCount===0 && bridge._initialId===0 && JSON.parse(bridge.GetStatus()).state==='error'"));
        QVERIFY(check(engine, "bridge.disable(); Object.keys(fixture.sources).length===0"));
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    GnomeBridgeTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "bridge.moc"
