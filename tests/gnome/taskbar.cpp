#include <QCoreApplication>
#include <QFile>
#include <QJSEngine>
#include <QJSValue>
#include <QRegularExpression>
#include <QTest>

namespace {
QString read(const QString &path){QFile file(path);return file.open(QIODevice::ReadOnly)?QString::fromUtf8(file.readAll()):QString();}
void prepare(QJSEngine &engine,const QString &setup={}){
    engine.globalObject().setProperty("globalThis",engine.globalObject());
    auto result=engine.evaluate(read(QStringLiteral(MONITOR_SOURCE_DIR "/tests/gnome/taskbar_fixture.js")),"taskbar_fixture.js");
    QVERIFY2(!result.isError(),qPrintable(result.toString()));
    QString source=read(QStringLiteral(MONITOR_SOURCE_DIR "/integrations/gnome/cyberdeck-v2@desktopmonitor.local/taskbar.js"));
    QVERIFY(!source.isEmpty());source.remove(QRegularExpression("^import .*;\\n",QRegularExpression::MultilineOption));
    source.replace("export class","class");source+="\nglobalThis.TaskbarController=TaskbarController;\n";
    result=engine.evaluate(source,"taskbar.js");QVERIFY2(!result.isError(),qPrintable(result.toString()));
    result=engine.evaluate(setup+";var bar=new TaskbarController('/fixture-extension');bar.enable();runIdle();");
    QVERIFY2(!result.isError(),qPrintable(result.toString()));
}
bool check(QJSEngine &engine,const QString &expression){const auto result=engine.evaluate(expression);if(result.isError())qWarning().noquote()<<result.toString();return !result.isError()&&result.toBool();}
}
class GnomeTaskbarTest final:public QObject{
    Q_OBJECT
private slots:
    void defaultOffDoesNotReserveSpaceOrChangeOtherExtensions(){
        QJSEngine e;prepare(e,"f.docks['ubuntu-dock@ubuntu.com']={uuid:'ubuntu-dock@ubuntu.com',enabled:true,state:1}");
        QVERIFY(check(e,"bar.getStatus().state==='inactive' && !bar.getStatus().prefEnabled && f.chrome.length===0 && f.disabled.length===0"));
        QVERIFY(check(e,"bar.disable();signalCount()===0&&Object.keys(f.sources).length===0&&f.monitors.every(x=>x.cancelled)"));
    }
    void favoriteAndRunningAppButtonsStayBoundAndInvokeTheCurrentNativeApp(){
        QJSEngine e;prepare(e,R"JS(putPref(true);var w=windowFixture(0,false),ignored=windowFixture(3,false);
            var favorite=app('favorite.desktop'),running=app('running.desktop',[w]),skip=app('skip.desktop',[ignored]);
            favorites.apps=[favorite,running];appSystem.running=[running,skip];tracker.focus_app=running)JS");
        QVERIFY(check(e,"bar.getStatus().enabled&&bar.getStatus().actorCount===1&&f.chrome.length===1&&bar._buttons.size===2"));
        QVERIFY(check(e,"bar._order.join(',')==='favorite.desktop,running.desktop'&&bar._buttons.get('running.desktop').button.classes.has('cyberdeck-v2-running')&&bar._buttons.get('running.desktop').button.classes.has('cyberdeck-v2-focused')"));
        QVERIFY(check(e,"var button=bar._buttons.get('favorite.desktop').button;button.emit('clicked');favorite.activations===1&&running.activations===0"));
        QVERIFY(check(e,"bar._buttons.get('running.desktop').button.emit('clicked');running.activations===1&&favorite.activations===1"));
        QVERIFY(check(e,"var replacement=app('favorite.desktop');favorites.apps=[replacement,running];favorites.emit('changed');runIdle();bar._buttons.get('favorite.desktop').button===button"));
        QVERIFY(check(e,"button.emit('clicked');replacement.activations===1&&favorite.activations===1"));
        QVERIFY(check(e,"bar._bar.children[0].emit('clicked');f.showApps===1"));
        QVERIFY(check(e,"bar.disable();w.deleted===0&&ignored.deleted===0&&button.destroyed&&f.chrome.length===0&&signalCount()===0"));
    }
    void appRemovalAndReorderingOnlyRetireTheAffectedOwnedActors(){
        QJSEngine e;prepare(e,"putPref(true);var a=app('a.desktop'),b=app('b.desktop');favorites.apps=[a,b]");
        QVERIFY(check(e,"var first=bar._buttons.get('a.desktop').button,second=bar._buttons.get('b.desktop').button;favorites.apps=[b,a];favorites.emit('changed');runIdle();bar._buttons.get('a.desktop').button===first&&bar._appsBox.children[0]===second"));
        QVERIFY(check(e,"favorites.apps=[b];favorites.emit('changed');runIdle();first.destroyed&&!second.destroyed&&bar._buttons.size===1"));
        QVERIFY(check(e,"bar.disable();signalCount()===0&&f.chrome.length===0"));
    }
    void runningAppMruChangesDoNotShuffleExistingTaskButtons(){
        QJSEngine e;prepare(e,"putPref(true);var pinned=app('pinned.desktop'),a=app('a.desktop',[windowFixture(0,false)]),b=app('b.desktop',[windowFixture(0,false)]);favorites.apps=[pinned];appSystem.running=[a,b]");
        QVERIFY(check(e,"var first=bar._buttons.get('a.desktop').button,second=bar._buttons.get('b.desktop').button;appSystem.running=[b,a];tracker.focus_app=b;tracker.emit('notify::focus-app');runIdle();bar._order.join(',')==='pinned.desktop,a.desktop,b.desktop'&&bar._buttons.get('a.desktop').button===first&&bar._buttons.get('b.desktop').button===second&&second.classes.has('cyberdeck-v2-focused')"));
        QVERIFY(check(e,"bar.disable();signalCount()===0&&f.chrome.length===0"));
    }
    void monitorAndScaleChangesKeepOneBottomStrutAndPreserveButtons(){
        QJSEngine e;prepare(e,"putPref(true);favorites.apps=[app('one.desktop')]");
        QVERIFY(check(e,"var actor=bar._bar,button=bar._buttons.get('one.desktop').button;f.chrome[0].options.affectsStruts&&f.chrome[0].options.trackFullscreen&&bar.getStatus().reserved.y+bar.getStatus().reserved.height===1050"));
        QVERIFY(check(e,"theme.scale_factor=2;theme.emit('changed');Main.layoutManager.primaryMonitor={index:1,x:1800,y:-20,width:1200,height:800};Main.layoutManager.emit('monitors-changed');runIdle();bar._bar===actor&&bar._buttons.get('one.desktop').button===button&&f.chrome.length===1&&bar.getStatus().reserved.monitor===1&&bar.getStatus().reserved.height===88&&bar.getStatus().reserved.y+88===780"));
        QVERIFY(check(e,"bar.getStatus().workarea.y+bar.getStatus().workarea.height===bar.getStatus().reserved.y"));
        QVERIFY(check(e,"Main.layoutManager.primaryMonitor=null;Main.layoutManager.emit('monitors-changed');runIdle();f.chrome.length===0&&bar.getStatus().reserved===null"));
        QVERIFY(check(e,"Main.layoutManager.primaryMonitor={index:0,x:0,y:0,width:1000,height:700};Main.layoutManager.emit('monitors-changed');runIdle();f.chrome.length===1&&bar.getStatus().actorCount===1"));
        QVERIFY(check(e,"bar.disable();f.chrome.length===0&&signalCount()===0"));
    }
    void overviewLockAndFullscreenVisibilityRespectTheNativeShell(){
        QJSEngine e;prepare(e,"putPref(true)");
        QVERIFY(check(e,"Main.overview.visible=true;Main.overview.emit('showing');!bar._bar.visible"));
        QVERIFY(check(e,"Main.overview.visible=false;Main.overview.emit('hidden');bar._bar.visible"));
        QVERIFY(check(e,"Main.sessionMode.isLocked=true;Main.sessionMode.emit('updated');!bar._bar.visible"));
        QVERIFY(check(e,"Main.sessionMode.isLocked=false;Main.sessionMode.emit('updated');bar._bar.visible"));
        QVERIFY(check(e,"f.fullscreen=true;global.display.emit('in-fullscreen-changed');runIdle();!bar._bar.visible"));
        QVERIFY(check(e,"bar.disable();signalCount()===0"));
    }
    void verticalWheelAndSmoothOverflowAreScopedAndClamped(){
        QJSEngine e;prepare(e,"putPref(true);favorites.apps=[app('one.desktop')]");
        QVERIFY(check(e,"var scroll=bar._scrollView,launcher=bar._bar.children[0];scroll.hadjustment={lower:10,upper:310,page_size:100,value:50,step_increment:5};scroll.overlay_scrollbars&&!Object.values(launcher.handlers).some(x=>x[0]==='scroll-event')"));
        QVERIFY(check(e,"scroll.emit('scroll-event',scrollEvent(Clutter.ScrollDirection.DOWN))===Clutter.EVENT_STOP&&scroll.hadjustment.value===74"));
        QVERIFY(check(e,"scroll.emit('scroll-event',scrollEvent(Clutter.ScrollDirection.UP))===Clutter.EVENT_STOP&&scroll.hadjustment.value===50"));
        QVERIFY(check(e,"scroll.emit('scroll-event',scrollEvent(Clutter.ScrollDirection.SMOOTH,0,999))===Clutter.EVENT_STOP&&scroll.hadjustment.value===210"));
        QVERIFY(check(e,"scroll.emit('scroll-event',scrollEvent(Clutter.ScrollDirection.SMOOTH,0,-999))===Clutter.EVENT_STOP&&scroll.hadjustment.value===10"));
        QVERIFY(check(e,"bar.disable();scroll.destroyed&&Object.keys(scroll.handlers).length===0&&bar._scrollView===null&&signalCount()===0"));
    }
    void nativeHorizontalEmulatedAndNonoverflowEventsPropagate(){
        QJSEngine e;prepare(e,"putPref(true)");
        QVERIFY(check(e,"var scroll=bar._scrollView;scroll.hadjustment={lower:0,upper:400,page_size:100,value:50,step_increment:30};scroll.emit('scroll-event',scrollEvent(Clutter.ScrollDirection.RIGHT))===Clutter.EVENT_PROPAGATE&&scroll.emit('scroll-event',scrollEvent(Clutter.ScrollDirection.SMOOTH,3,1))===Clutter.EVENT_PROPAGATE&&scroll.emit('scroll-event',scrollEvent(Clutter.ScrollDirection.DOWN,0,0,Clutter.EventFlags.POINTER_EMULATED))===Clutter.EVENT_PROPAGATE&&scroll.hadjustment.value===50"));
        QVERIFY(check(e,"scroll.hadjustment.upper=100;scroll.emit('scroll-event',scrollEvent(Clutter.ScrollDirection.DOWN))===Clutter.EVENT_PROPAGATE&&scroll.hadjustment.value===50"));
        QVERIFY(check(e,"scroll.hadjustment.upper=Infinity;!bar._setHorizontal(200)&&scroll.hadjustment.value===50"));
        QVERIFY(check(e,"scroll.hadjustment.upper=400;!bar._setHorizontal(NaN)&&!bar._setHorizontal(null)&&scroll.hadjustment.value===50"));
        QVERIFY(check(e,"bar.disable();signalCount()===0"));
    }
    void keyboardFocusRevealsOffscreenButtonsWithinAdjustmentBounds(){
        QJSEngine e;prepare(e,"putPref(true);favorites.apps=[app('one.desktop')]");
        QVERIFY(check(e,"var scroll=bar._scrollView,button=bar._buttons.get('one.desktop').button;scroll.width=100;scroll.testX=100;button.width=32;button.testX=600;scroll.hadjustment={lower:10,upper:310,page_size:100,value:70,step_increment:24};button.emit('key-focus-in');scroll.hadjustment.value===210"));
        QVERIFY(check(e,"button.testX=-100;button.emit('key-focus-in');scroll.hadjustment.value===10"));
        QVERIFY(check(e,"button.testX=130;scroll.hadjustment.value=50;button.emit('key-focus-in');scroll.hadjustment.value===50"));
        QVERIFY(check(e,"Main.overview.visible=true;Main.overview.emit('showing');button.testX=600;button.emit('key-focus-in');scroll.hadjustment.value===50"));
        QVERIFY(check(e,"bar.disable();button.destroyed&&Object.keys(button.handlers).length===0&&signalCount()===0"));
    }
    void rtlFocusUsesLogicalAdjustmentDirectionWithoutHijackingHorizontalEvents(){
        QJSEngine e;prepare(e,"putPref(true);favorites.apps=[app('one.desktop')]");
        QVERIFY(check(e,"var scroll=bar._scrollView,button=bar._buttons.get('one.desktop').button;scroll.textDirection=Clutter.TextDirection.RTL;scroll.testX=100;scroll.width=100;button.width=32;button.testX=80;scroll.hadjustment={lower:0,upper:500,page_size:100,value:200,step_increment:24};button.emit('key-focus-in');scroll.hadjustment.value===220"));
        QVERIFY(check(e,"button.testX=230;button.emit('key-focus-in');scroll.hadjustment.value===158"));
        QVERIFY(check(e,"scroll.emit('scroll-event',scrollEvent(Clutter.ScrollDirection.LEFT))===Clutter.EVENT_PROPAGATE&&scroll.hadjustment.value===158"));
        QVERIFY(check(e,"bar.disable();f.chrome.length===0&&Object.keys(f.sources).length===0&&signalCount()===0"));
    }
    void knownDocksAreRecordedBeforeDisableAndOnlyOwnedChangesAreRestored(){
        QJSEngine e;prepare(e,R"JS(putPref(true);f.docks['ubuntu-dock@ubuntu.com']={uuid:'ubuntu-dock@ubuntu.com',enabled:true,state:1};
            f.docks['unrelated@example.invalid']={uuid:'unrelated@example.invalid',enabled:true,state:1})JS");
        QVERIFY(check(e,"f.disabled.join(',')==='ubuntu-dock@ubuntu.com'&&f.ledgerBeforeDisable.every(Boolean)&&f.files[ledgerPath].mode===384&&bar.getStatus().ownedDockUUIDs[0]==='ubuntu-dock@ubuntu.com'"));
        QVERIFY(check(e,"putPref(false);notifyPreferences();f.chrome.length===0&&f.restored.join(',')==='ubuntu-dock@ubuntu.com'&&f.docks['unrelated@example.invalid'].enabled&&!f.files[ledgerPath]"));
        QVERIFY(check(e,"bar.disable();signalCount()===0&&Object.keys(f.sources).length===0"));
    }
    void lateEnabledDockRemovesTheBarUntilDisableIsConfirmed(){
        QJSEngine e;prepare(e,"putPref(true)");
        QVERIFY(check(e,"f.deferDisable=true;var dock={uuid:'ubuntu-dock@ubuntu.com',enabled:true,state:1};f.docks[dock.uuid]=dock;Main.extensionManager.emit('extension-state-changed',dock);f.chrome.length===0"));
        QVERIFY(check(e,"runIdle();bar.getStatus().state==='waiting-for-docks'&&f.chrome.length===0&&f.ledgerBeforeDisable.every(Boolean)"));
        QVERIFY(check(e,"dock.enabled=false;dock.state=2;Main.extensionManager.emit('extension-state-changed',dock);runIdle();f.chrome.length===1&&bar.getStatus().state==='active'"));
        QVERIFY(check(e,"bar.disable();f.docks[dock.uuid].enabled&&f.chrome.length===0&&Object.keys(f.sources).length===0&&signalCount()===0"));
    }
    void temporaryExtensionRebaseRetainsDockOwnershipUntilTrueDisable(){
        QJSEngine e;prepare(e,"putPref(true);f.docks['cyberdeck-v2@desktopmonitor.local']={uuid:'cyberdeck-v2@desktopmonitor.local',enabled:true,state:1};f.docks['ubuntu-dock@ubuntu.com']={uuid:'ubuntu-dock@ubuntu.com',enabled:true,state:1}");
        QVERIFY(check(e,"bar.disable(true);f.chrome.length===0&&f.files[ledgerPath]&&!f.docks['ubuntu-dock@ubuntu.com'].enabled&&f.restored.length===0&&signalCount()===0&&Object.keys(f.sources).length===0"));
        QVERIFY(check(e,"bar=new TaskbarController('/fixture-extension');bar.enable();runIdle();bar.getStatus().actorCount===1&&bar.getStatus().ownedDockUUIDs[0]==='ubuntu-dock@ubuntu.com'&&f.disabled.length===1"));
        QVERIFY(check(e,"f.docks['cyberdeck-v2@desktopmonitor.local'].enabled=false;f.docks['cyberdeck-v2@desktopmonitor.local'].state=3;bar.disable();f.docks['ubuntu-dock@ubuntu.com'].enabled&&!f.files[ledgerPath]&&f.chrome.length===0&&signalCount()===0"));
    }
    void malformedPreferencesCanRecoverThroughTheFileMonitor(){
        QJSEngine e;prepare(e,"putPref(true);f.files[prefPath].text='{\"schemaVersion\":1,\"enabled\":\"bad\"}'");
        QVERIFY(check(e,"bar.getStatus().state==='error'&&f.chrome.length===0"));
        QVERIFY(check(e,"putPref(true);notifyPreferences();bar.getStatus().state==='active'&&f.chrome.length===1"));
        QVERIFY(check(e,"bar.disable();signalCount()===0&&f.chrome.length===0&&Object.keys(f.sources).length===0"));
    }
    void disableRestoresADockWhoseDisableIntentIsStillTransitioning(){
        QJSEngine e;prepare(e,"putPref(true);f.deferDisable=true;f.docks['ubuntu-dock@ubuntu.com']={uuid:'ubuntu-dock@ubuntu.com',enabled:true,state:1}");
        QVERIFY(check(e,"bar.getStatus().state==='waiting-for-docks'&&f.files[ledgerPath]"));
        QVERIFY(check(e,"f.docks['ubuntu-dock@ubuntu.com'].enabled=false;putPref(false);bar.reload();f.restored.join(',')==='ubuntu-dock@ubuntu.com'&&f.docks['ubuntu-dock@ubuntu.com'].enabled&&!f.files[ledgerPath]&&f.chrome.length===0"));
        QVERIFY(check(e,"bar.disable();signalCount()===0&&Object.keys(f.sources).length===0"));
    }
    void failedDockRestorationRetainsItsPrivateRecoveryLedger(){
        QJSEngine e;prepare(e,"putPref(true);f.docks['ubuntu-dock@ubuntu.com']={uuid:'ubuntu-dock@ubuntu.com',enabled:true,state:1}");
        QVERIFY(check(e,"f.failRestore=true;bar.disable();bar.getStatus().state==='error'&&f.files[ledgerPath]&&f.chrome.length===0&&signalCount()===0"));
        QVERIFY(check(e,"f.failRestore=false;bar.enable();putPref(false);bar.reload();bar.disable();!f.files[ledgerPath]&&f.docks['ubuntu-dock@ubuntu.com'].enabled&&signalCount()===0"));
    }
    void invalidPreferencesAndForeignLedgersNeverChangeExtensions_data(){
        QTest::addColumn<QString>("setup");
        QTest::newRow("non-boolean")<<QStringLiteral("putPref(true);f.files[prefPath].text='{\"schemaVersion\":1,\"enabled\":\"true\"}'");
        QTest::newRow("public-mode")<<QStringLiteral("putPref(true);f.files[prefPath].mode=420");
        QTest::newRow("symlink")<<QStringLiteral("putPref(true);f.files[prefPath].symlink=true");
        QTest::newRow("other-user")<<QStringLiteral("putPref(true);f.files[prefPath].uid=2000");
        QTest::newRow("oversized")<<QStringLiteral("putPref(true);f.files[prefPath].text=' '.repeat(16385)");
        QTest::newRow("foreign-ledger")<<QStringLiteral("putPref(true);f.files[ledgerPath]={mode:384,uid:1000,text:JSON.stringify({schemaVersion:1,extensionUuid:'foreign',disabledDocks:['unrelated@example.invalid']})}");
    }
    void invalidPreferencesAndForeignLedgersNeverChangeExtensions(){
        QFETCH(QString,setup);QJSEngine e;prepare(e,setup+";f.docks['unrelated@example.invalid']={uuid:'unrelated@example.invalid',enabled:true,state:1}");
        QVERIFY(check(e,"bar.getStatus().state==='error'&&f.chrome.length===0&&f.disabled.length===0&&f.restored.length===0&&f.docks['unrelated@example.invalid'].enabled"));
        QVERIFY(check(e,"bar.disable();f.chrome.length===0&&Object.keys(f.sources).length===0&&signalCount()===0"));
    }
    void partialChromeConstructionFailureOnlyDestroysItsUnregisteredActors(){
        QJSEngine e;prepare(e,"putPref(true);f.failChrome=true");
        QVERIFY(check(e,"bar.getStatus().state==='error'&&f.chrome.length===0&&f.chromeRemovals===0&&f.actors.filter(x=>x.classes.has('cyberdeck-v2-taskbar-chrome')).every(x=>x.destroyed)"));
        QVERIFY(check(e,"bar.disable();signalCount()===0&&Object.keys(f.sources).length===0"));
    }
    void dockPolicyChangeRetainsRecoveryInsteadOfDiscardingOwnership(){
        QJSEngine e;prepare(e,"putPref(true);f.docks['ubuntu-dock@ubuntu.com']={uuid:'ubuntu-dock@ubuntu.com',enabled:true,state:1,canChange:true}");
        QVERIFY(check(e,"f.docks['ubuntu-dock@ubuntu.com'].canChange=false;bar.disable();bar.getStatus().state==='error'&&f.files[ledgerPath]&&f.restored.length===0&&!f.docks['ubuntu-dock@ubuntu.com'].enabled&&f.chrome.length===0"));
        QVERIFY(check(e,"f.docks['ubuntu-dock@ubuntu.com'].canChange=true;bar.enable();runIdle();putPref(false);bar.reload();bar.disable();!f.files[ledgerPath]&&f.docks['ubuntu-dock@ubuntu.com'].enabled&&signalCount()===0"));
    }
    void shellShutdownCancelsQueuedWorkBeforeDisposedActorsCanBeReused_data(){
        QTest::addColumn<bool>("uiGroupFirst");QTest::newRow("ui-group-before-nested-loop")<<true;QTest::newRow("global-fallback-after-disposal")<<false;
    }
    void shellShutdownCancelsQueuedWorkBeforeDisposedActorsCanBeReused(){
        QFETCH(bool,uiGroupFirst);QJSEngine e;prepare(e,"putPref(true);favorites.apps=[app('one.desktop')];f.docks['ubuntu-dock@ubuntu.com']={uuid:'ubuntu-dock@ubuntu.com',enabled:true,state:1}");
        QVERIFY(check(e,"var ledger=f.files[ledgerPath].text,chrome=bar._chrome;favorites.emit('changed');var stale=f.sources[bar._idleId].callback,actors=f.actors.length,disabled=f.disabled.length,removals=f.chromeRemovals;true"));
        QVERIFY(check(e,uiGroupFirst?"Main.layoutManager.uiGroup.destroy();f.chrome=[];true":"chrome.destroy();Main.panel.destroy();f.chrome=[];global.emit('shutdown');true"));
        QVERIFY(check(e,"runIdle();stale();!bar._enabled&&bar._bar===null&&bar._chrome===null&&bar.getStatus().workarea===null&&f.chrome.length===0&&f.actors.length===actors&&f.disabled.length===disabled&&f.restored.length===0&&f.files[ledgerPath].text===ledger&&f.chromeRemovals===removals&&Object.keys(f.sources).length===0&&signalCount()===0&&f.monitors.every(x=>x.cancelled)"));
        QVERIFY(check(e,"global.emit('shutdown');bar.disable();bar.enable();runIdle();bar._bar===null&&f.restored.length===0&&f.actors.length===actors&&Object.keys(f.sources).length===0"));
    }
    void shellShutdownCancelsDockRetryAndKeepsRecoveryOwnership(){
        QJSEngine e;prepare(e,"putPref(true);f.deferDisable=true;f.docks['ubuntu-dock@ubuntu.com']={uuid:'ubuntu-dock@ubuntu.com',enabled:true,state:1}");
        QVERIFY(check(e,"var retry=f.sources[bar._retryId].callback,disabled=f.disabled.length,ledger=f.files[ledgerPath].text;Main.layoutManager.uiGroup.destroy();f.chrome=[];retry();runIdle();runTimer();global.emit('shutdown');bar.disable();!bar._enabled&&bar._bar===null&&Object.keys(f.sources).length===0&&signalCount()===0&&f.disabled.length===disabled&&f.restored.length===0&&f.files[ledgerPath].text===ledger"));
    }
    void repeatedEnableDisableCleansOnlyItsActorsSourcesAndTopbarClass(){
        QJSEngine e;prepare(e,"putPref(true)");
        QVERIFY(check(e,"var actor=bar._bar;bar.enable();bar._bar===actor&&f.chrome.length===1&&Main.panel.classes.has('foreign-panel-class')&&Main.panel.classes.has('cyberdeck-v2-topbar')"));
        QVERIFY(check(e,"favorites.emit('changed');bar.disable();actor.destroyed&&f.chrome.length===0&&signalCount()===0&&Object.keys(f.sources).length===0&&f.monitors.every(x=>x.cancelled)&&Main.panel.classes.has('foreign-panel-class')&&!Main.panel.classes.has('cyberdeck-v2-topbar')"));
        QVERIFY(check(e,"bar.enable();runIdle();bar._bar!==actor&&f.chrome.length===1;bar.disable();f.chrome.length===0&&signalCount()===0&&Object.keys(f.sources).length===0"));
    }
};
QTEST_GUILESS_MAIN(GnomeTaskbarTest)
#include "taskbar.moc"
