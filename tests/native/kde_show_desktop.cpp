#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <csignal>
#include <functional>

namespace {
volatile std::sig_atomic_t interrupted = 0;
void onSignal(int signal) { interrupted = signal; }
const QString reportInterface = QStringLiteral("org.desktopmonitor.NativeKdeRegression.Report");
}

class NativeCheck final : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.desktopmonitor.NativeKdeRegression.Report")
public:
    NativeCheck() : bus(QDBusConnection::sessionBus()),
        properties("org.kde.KWin", "/KWin", "org.freedesktop.DBus.Properties", bus),
        shortcuts("org.kde.kglobalaccel", "/component/kwin", "org.kde.kglobalaccel.Component", bus),
        effects("org.kde.KWin", "/Effects", "org.freedesktop.DBus.Properties", bus),
        scripting("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", bus)
    {
        clock.start();
        for (auto *interface : {&properties, &shortcuts, &effects, &scripting}) interface->setTimeout(500);
        effectPoll.setInterval(100);
        connect(&effectPoll, &QTimer::timeout, this, &NativeCheck::sampleEffects);
    }
    ~NativeCheck() { cleanup(); }
    QString renderer;
    QString failure;
    QString phase = QStringLiteral("preflight");
    bool initial = false;
    bool initialKnown = false;
    bool guard = false;
    bool showing = false;
    bool ready = false;
    QJsonArray windows;
    QJsonObject active;
    QJsonArray activeEffects;

    void record(QJsonObject object)
    {
        object.insert("elapsedMs", clock.elapsed()); object.insert("unixMs", QDateTime::currentMSecsSinceEpoch());
        object.insert("phase", phase); object.insert("showingDesktop", showing);
        QTextStream(stdout) << QJsonDocument(object).toJson(QJsonDocument::Compact) << Qt::endl;
    }
    bool fail(const QString &message)
    {
        if (failure.isEmpty()) {
            failure = message;
            record({{"event", "failure"}, {"message", message}, {"active", active}, {"activeEffects", activeEffects}, {"rendererWindows", windows}});
        }
        return false;
    }
    bool readShowing()
    {
        const QDBusReply<QDBusVariant> reply = properties.call("Get", "org.kde.KWin", "showingDesktop");
        if (!reply.isValid()) return fail(QStringLiteral("Cannot read native KWin Show Desktop state."));
        showing = reply.value().variant().toBool();
        return !guard || showing || fail(QStringLiteral("Unexpected Show Desktop reset; trace records concurrent events, not an assumed cause."));
    }
    bool waitUntil(const std::function<bool()> &condition, int timeoutMs)
    {
        QElapsedTimer deadline; deadline.start();
        do {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            if (interrupted) return fail(QStringLiteral("Interrupted; this cycle is not a pass."));
            if (clock.elapsed() >= 45000) return fail(QStringLiteral("Native scenario exceeded its work deadline."));
            if (!failure.isEmpty()) return false;
            if (condition()) return failure.isEmpty();
            QThread::msleep(10);
        } while (deadline.elapsed() < timeoutMs);
        return false;
    }
    bool setShowing(bool desired)
    {
        if (!readShowing()) return false;
        if (showing == desired) return true;
        const auto result = shortcuts.call("invokeShortcut", "Show Desktop");
        if (result.type() == QDBusMessage::ErrorMessage) return fail(QStringLiteral("Native KGlobalAccel Show Desktop action failed."));
        if (!waitUntil([&] { return readShowing() && showing == desired; }, 1500))
            return fail(QStringLiteral("Native Show Desktop action did not reach the requested state."));
        return true;
    }
    QJsonObject command(const QStringList &args, bool *normal = nullptr)
    {
        QProcess process; process.setProcessChannelMode(QProcess::MergedChannels); process.start(renderer, args);
        bool ok = process.waitForStarted(750) && process.waitForFinished(1500);
        if (!ok) { process.kill(); process.waitForFinished(250); }
        if (normal) *normal = ok && process.exitStatus() == QProcess::NormalExit;
        return QJsonDocument::fromJson(process.readAll().trimmed()).object();
    }
    bool loadScript(const QByteArray &body)
    {
        const QString name = QStringLiteral("native-kde-regression-%1").arg(QUuid::createUuid().toString(QUuid::Id128));
        const QString path = QDir(directory.path()).filePath(name + QStringLiteral(".js"));
        QFile file(path);
        const QByteArray config = "const destination=" + QJsonDocument(QJsonArray{service}).toJson(QJsonDocument::Compact) + ";\n";
        if (!file.open(QIODevice::WriteOnly) || file.write(config + body) != config.size() + body.size())
            return fail(QStringLiteral("Cannot write the private native test script."));
        file.close();
        const QDBusReply<int> loaded = scripting.call("loadScript", path, name);
        if (!loaded.isValid() || loaded.value() < 0) return fail(QStringLiteral("KWin refused the private native test script."));
        scripts.append(name);
        QDBusInterface script("org.kde.KWin", QStringLiteral("/Scripting/Script%1").arg(loaded.value()), "org.kde.kwin.Script", bus);
        script.setTimeout(500);
        if (script.call("run").type() == QDBusMessage::ErrorMessage) return fail(QStringLiteral("KWin could not run the private native test script."));
        return true;
    }
    bool prepare()
    {
        if (!bus.isConnected() || !directory.isValid()) return fail(QStringLiteral("A writable temporary directory and graphical session bus are required."));
        const QDBusReply<QString> owner = bus.interface()->serviceOwner("org.kde.KWin");
        if (!owner.isValid()) return fail(QStringLiteral("This explicit test requires a real KWin session."));
        kwinOwner = owner.value();
        service = QStringLiteral("org.desktopmonitor.NativeKdeRegression.p%1.u%2").arg(QCoreApplication::applicationPid())
            .arg(QUuid::createUuid().toString(QUuid::Id128));
        if (!bus.registerService(service) || !bus.registerObject("/Report", this, QDBusConnection::ExportAllSlots))
            return fail(QStringLiteral("Cannot register the private native test receiver."));
        if (!bus.connect("org.kde.KWin", "/KWin", "org.kde.KWin", "showingDesktopChanged", this, SLOT(showingChanged(bool))))
            return fail(QStringLiteral("Cannot subscribe to the native Show Desktop signal."));
        if (!readShowing()) return false;
        initial = showing; initialKnown = true;
        const auto status = command({"--status"});
        if (status.isEmpty() || status.value("running").toBool()) return fail(QStringLiteral("Refusing an existing v2 instance or ambiguous control status."));
        const auto session = command({"--check-session"});
        if (session.value("backend").toString() != "wayland-layer-shell"
            || !session.value("ordinaryWindowFallback").isBool() || session.value("ordinaryWindowFallback").toBool())
            return fail(QStringLiteral("The supplied renderer must support native KDE Wayland layer-shell without fallback."));
        if (!loadScript(observerScript())) return false;
        if (!waitUntil([&] { return ready; }, 1500)) return fail(QStringLiteral("The native observation script did not become ready."));
        if (!windows.isEmpty()) return fail(QStringLiteral("Refusing existing v2 compositor surfaces, including another prefix."));
        sampleEffects(); effectPoll.start();
        record({{"event", "preflight-ready"}, {"initialShowingDesktop", initial}});
        return true;
    }
    bool startOwn()
    {
        child.setProcessChannelMode(QProcess::MergedChannels); child.start(renderer, {"--session"});
        if (!child.waitForStarted(750)) return fail(QStringLiteral("Cannot launch the supplied renderer child."));
        ownPid = child.processId();
        record({{"event", "own-child-started"}, {"pid", ownPid}});
        if (!waitUntil([&] {
            if (!readShowing()) return false;
            if (child.state() == QProcess::NotRunning) return fail(QStringLiteral("Owned renderer exited before native mapping."));
            for (const auto &value : windows) {
                const auto window = value.toObject();
                if (window.value("pid").toInteger() != ownPid) continue;
                if (!window.value("desktopWindow").toBool() || window.value("normalWindow").toBool()
                    || !window.value("skipTaskbar").toBool() || !window.value("skipPager").toBool()
                    || window.value("frame").toObject().value("width").toInt() <= 0
                    || window.value("frame").toObject().value("height").toInt() <= 0
                    || window.value("frame") != window.value("client") || window.value("frame") != window.value("workarea")) return false;
                bool normal = false;
                const auto state = command({"--status"}, &normal);
                return normal && state.value("pid").toInteger() == ownPid && state.value("fontReady").toBool()
                    && state.value("backend").toString() == "wayland-layer-shell" && state.value("desktopSurface").toBool()
                    && state.value("normalWindowFallback").isBool() && !state.value("normalWindowFallback").toBool()
                    && QFileInfo(state.value("executable").toString()).canonicalFilePath() == renderer;
            }
            return false;
        }, 4000)) return fail(QStringLiteral("Owned native desktop role/exclusion/work-area readiness failed."));
        return true;
    }
    bool focusOwn()
    {
        focusAcknowledged = false;
        const QByteArray body = QByteArray("const requiredPid=") + QByteArray::number(ownPid) + R"JS(;
(function(){const found=workspace.windowList().filter(function(w){return w.pid===requiredPid && w.desktopWindow && !w.normalWindow && (String(w.resourceClass)==="desktop-monitor-v2" || String(w.resourceClass)==="cyberdeck-v2" || String(w.resourceClass)==="org.desktopmonitor.DesktopMonitorV2" || String(w.desktopFileName)==="org.desktopmonitor.DesktopMonitorV2");});
if(found.length!==1){callDBus(destination[0],"/Report","org.desktopmonitor.NativeKdeRegression.Report","submit",JSON.stringify({event:"script-error",message:"Refused ambiguous/non-native own-child activation"}));return;}
workspace.activeWindow=found[0];callDBus(destination[0],"/Report","org.desktopmonitor.NativeKdeRegression.Report","submit",JSON.stringify({event:"own-focus-request",pid:requiredPid}));})();
)JS";
        if (!loadScript(body)) return false;
        if (!waitUntil([&] {
            return readShowing() && focusAcknowledged && active.value("pid").toInteger() == ownPid
                && active.value("desktopWindow").toBool() && !active.value("normalWindow").toBool();
        }, 1000)) return fail(QStringLiteral("Own native desktop focus was not confirmed."));
        return true;
    }
    bool observe()
    {
        QElapsedTimer observation; observation.start();
        while (observation.elapsed() < 15000) {
            if (!waitUntil([&] { return readShowing(); }, 100)) return false;
            if (child.state() == QProcess::NotRunning) return fail(QStringLiteral("Owned renderer exited during refresh observation."));
            QThread::msleep(50);
        }
        return true;
    }
    bool stopOwn()
    {
        const auto status = command({"--status"});
        if (status.value("pid").toInteger() != ownPid
            || QFileInfo(status.value("executable").toString()).canonicalFilePath() != renderer)
            return fail(QStringLiteral("Control identity changed; refusing to stop any other renderer."));
        const auto stopped = command({"--stop"});
        if (!stopped.value("stopping").toBool()) return fail(QStringLiteral("Owned child did not acknowledge stop."));
        if (!waitUntil([&] { return child.state() == QProcess::NotRunning; }, 2000)) return fail(QStringLiteral("Owned child did not exit after stop."));
        if (child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0) return fail(QStringLiteral("Owned child shutdown was unsuccessful."));
        const QByteArray diagnostics = child.readAll();
        record({{"event", "own-child-stopped"}, {"pid", ownPid}, {"diagnosticBytes", diagnostics.size()}});
        if (!diagnostics.isEmpty()) return fail(QStringLiteral("Owned renderer emitted diagnostics; cycle is not clean."));
        return readShowing();
    }
    bool legacyControl()
    {
        phase = "legacy-negative-control";
        if (!setShowing(false)) return false;
        QProcess legacy; legacy.start(QCoreApplication::applicationFilePath(), {"--legacy-once"});
        if (!legacy.waitForStarted(750) || !legacy.waitForFinished(1500) || legacy.exitCode() != 0) {
            legacy.kill(); legacy.waitForFinished(250); return fail(QStringLiteral("Legacy one-shot control did not confirm its true state."));
        }
        if (!waitUntil([&] { return readShowing() && !showing; }, 1500)) return fail(QStringLiteral("Legacy caller-reset negative control did not reproduce on this KWin version."));
        record({{"event", "legacy-caller-reset-observed"}, {"scope", "negative control only; no attribution of historical resets"}});
        return true;
    }
    void cleanup()
    {
        if (cleaned) return;
        cleaned = true; guard = false; phase = "cleanup"; effectPoll.stop();
        if (child.state() != QProcess::NotRunning) {
            const auto owned = command({"--status"});
            if (owned.value("pid").toInteger() == child.processId()
                && QFileInfo(owned.value("executable").toString()).canonicalFilePath() == renderer) {
                command({"--stop"});
                child.waitForFinished(750);
            }
            if (child.state() != QProcess::NotRunning) {
                child.terminate();
                if (!child.waitForFinished(750)) { child.kill(); child.waitForFinished(750); }
            }
        }
        bool unloaded = true;
        for (auto it = scripts.crbegin(); it != scripts.crend(); ++it) {
            const QDBusReply<bool> result = scripting.call("unloadScript", *it);
            unloaded = result.isValid() && result.value() && unloaded;
        }
        bool restored = true;
        if (initialKnown) {
            const QDBusReply<QDBusVariant> state = properties.call("Get", "org.kde.KWin", "showingDesktop");
            restored = state.isValid();
            if (restored && state.value().variant().toBool() != initial) {
                shortcuts.call("invokeShortcut", "Show Desktop");
                QElapsedTimer wait; wait.start(); restored = false;
                while (wait.elapsed() < 1000) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
                    const QDBusReply<QDBusVariant> current = properties.call("Get", "org.kde.KWin", "showingDesktop");
                    if (current.isValid() && current.value().variant().toBool() == initial) { showing = initial; restored = true; break; }
                    QThread::msleep(10);
                }
            }
        }
        if (!unloaded || !restored) fail(QStringLiteral("Cleanup could not unload own scripts or restore initial Show Desktop state."));
        record({{"event", "cleanup"}, {"ownScriptsUnloaded", unloaded}, {"initialStateRestored", restored}});
        bus.unregisterObject("/Report"); if (!service.isEmpty()) bus.unregisterService(service);
    }
public slots:
    void showingChanged(bool value)
    {
        showing = value; record({{"event", "showingDesktopChanged"}, {"active", active}, {"activeEffects", activeEffects}});
        if (guard && !value) fail(QStringLiteral("Unexpected Show Desktop reset; this cycle fails without rearming."));
    }
    void submit(const QString &json)
    {
        if (!calledFromDBus() || message().service() != kwinOwner || json.size() > 65536) return;
        const auto document = QJsonDocument::fromJson(json.toUtf8()); if (!document.isObject()) return;
        const auto object = document.object(); const auto event = object.value("event").toString();
        if (object.contains("windows")) windows = object.value("windows").toArray();
        if (object.contains("active")) active = object.value("active").toObject();
        if (event == "watch-ready") ready = true;
        if (event == "own-focus-request" && object.value("pid").toInteger() == ownPid) focusAcknowledged = true;
        record(object);
        if (event == "script-error") fail(object.value("message").toString());
    }
private:
    void sampleEffects()
    {
        const QDBusReply<QDBusVariant> result = effects.call("Get", "org.kde.kwin.Effects", "activeEffects");
        if (!result.isValid()) { fail(QStringLiteral("Cannot read active KWin effects for reset attribution.")); return; }
        QStringList list = result.value().variant().toStringList(); list.sort();
        const auto current = QJsonArray::fromStringList(list);
        if (!effectsKnown || current != activeEffects) { activeEffects = current; effectsKnown = true; record({{"event", "activeEffectsChanged"}, {"activeEffects", current}}); }
    }
    QByteArray observerScript() const
    {
        return R"JS((function(){
function v2(w){return String(w.desktopFileName)==="org.desktopmonitor.DesktopMonitorV2" || String(w.resourceClass)==="org.desktopmonitor.DesktopMonitorV2" || String(w.resourceClass)==="desktop-monitor-v2" || String(w.resourceClass)==="cyberdeck-v2";}
function rect(r){return {x:r.x,y:r.y,width:r.width,height:r.height};}
function snap(w){if(!w)return null;try{return {pid:w.pid,resourceClass:String(w.resourceClass),desktopWindow:!!w.desktopWindow,normalWindow:!!w.normalWindow,minimized:!!w.minimized,active:!!w.active,skipTaskbar:!!w.skipTaskbar,skipPager:!!w.skipPager,skipSwitcher:!!w.skipSwitcher,frame:rect(w.frameGeometry),client:rect(w.clientGeometry),workarea:rect(workspace.clientArea(KWin.MaximizeArea,w))};}catch(e){return {unavailable:true};}}
function send(event,w){callDBus(destination[0],"/Report","org.desktopmonitor.NativeKdeRegression.Report","submit",JSON.stringify({event:event,scriptUnixMs:Date.now(),active:snap(workspace.activeWindow),changed:snap(w),windows:workspace.windowList().filter(v2).map(snap)}));}
function added(w){if(v2(w)&&w.frameGeometryChanged)w.frameGeometryChanged.connect(function(){send("geometryChanged",w);});send("windowAdded",w);}
try{workspace.windowAdded.connect(added);workspace.windowRemoved.connect(function(w){send("windowRemoved",w);});workspace.windowActivated.connect(function(w){send("windowActivated",w);});send("watch-ready",null);}catch(e){callDBus(destination[0],"/Report","org.desktopmonitor.NativeKdeRegression.Report","submit",JSON.stringify({event:"script-error",message:String(e)}));}})();
)JS";
    }
    QDBusConnection bus;
    QDBusInterface properties, shortcuts, effects, scripting;
    QElapsedTimer clock;
    QTimer effectPoll;
    QTemporaryDir directory;
    QProcess child;
    QString service, kwinOwner;
    QStringList scripts;
    qint64 ownPid = 0;
    bool cleaned = false, effectsKnown = false, focusAcknowledged = false;
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCommandLineParser parser; parser.addHelpOption();
    parser.setApplicationDescription("Explicit native KDE regression; changes Show Desktop temporarily. Not an offscreen/CTest check. JSONL trace is written to stdout.");
    parser.addOption({"renderer", "Absolute renderer executable; existing instances are refused.", "absolute-path"});
    parser.addOption({"legacy-control", "Also run the separately classified one-shot-caller negative control."});
    parser.addOption({"legacy-once", "Internal negative-control child: confirm showDesktop(true), then disconnect."});
    parser.process(app);
    if (parser.isSet("legacy-once")) {
        QDBusInterface kwin("org.kde.KWin", "/KWin", "org.kde.KWin"); kwin.setTimeout(500);
        QDBusInterface properties("org.kde.KWin", "/KWin", "org.freedesktop.DBus.Properties"); properties.setTimeout(500);
        if (kwin.call("showDesktop", true).type() == QDBusMessage::ErrorMessage) return 2;
        const QDBusReply<QDBusVariant> state = properties.call("Get", "org.kde.KWin", "showingDesktop");
        return state.isValid() && state.value().variant().toBool() ? 0 : 2;
    }
    const QFileInfo renderer(parser.value("renderer"));
    if (!QDir::isAbsolutePath(renderer.filePath()) || !renderer.isFile() || !renderer.isExecutable()) {
        QTextStream(stderr) << "Pass --renderer with an explicit absolute executable path.\n"; return 2;
    }
    std::signal(SIGINT, onSignal); std::signal(SIGTERM, onSignal);
    NativeCheck check; check.renderer = renderer.canonicalFilePath();
    bool ok = check.prepare();
    if (ok && parser.isSet("legacy-control")) ok = check.legacyControl();
    if (ok) {
        check.phase = "first-map-in-initial-state";
        ok = check.setShowing(check.initial);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        const qint64 ordinaryPid = !check.initial && check.active.value("normalWindow").toBool()
            ? check.active.value("pid").toInteger() : 0;
        check.record({{"event", "scenario-coverage"}, {"initialShowingDesktop", check.initial},
            {"firstMapShowingDesktop", check.initial}, {"ordinaryFocusCompared", ordinaryPid > 0},
            {"ordinaryPidBeforeFirstMap", ordinaryPid}, {"secondMapShowingDesktop", true},
            {"focusTiming", "immediate-after-mapping"}});
        check.guard = ok && check.initial;
        if (ok) ok = check.startOwn();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        if (ok && (!check.readShowing() || check.showing != check.initial))
            ok = check.fail(QStringLiteral("First mapping changed the initial Show Desktop state."));
        if (ok && ordinaryPid > 0 && check.active.value("pid").toInteger() != ordinaryPid)
            ok = check.fail(QStringLiteral("First mapping stole focus from the active ordinary application."));
    }
    if (ok) {
        check.phase = "first-cycle-native-action-focus-refresh-stop";
        ok = check.setShowing(true);
        check.guard = ok;
        if (ok) ok = check.focusOwn() && check.observe() && check.stopOwn();
    }
    if (ok) {
        check.phase = "second-cycle-map-while-true-focus-refresh-stop";
        ok = check.startOwn() && check.focusOwn() && check.observe() && check.stopOwn();
    }
    check.cleanup();
    ok = ok && check.failure.isEmpty() && !interrupted;
    check.record({{"event", "result"}, {"result", ok ? "PASS" : "FAIL"}, {"refreshObservationSeconds", ok ? 30 : 0}, {"interrupted", int(interrupted)}});
    return ok ? 0 : 1;
}

#include "kde_show_desktop.moc"
