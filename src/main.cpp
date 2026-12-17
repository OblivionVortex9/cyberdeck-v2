#include "AppModel.h"
#include "DesktopControl.h"
#include "DesktopHost.h"
#include "DesktopPolicy.h"
#include "InstallationCheck.h"
#include "WaylandProbe.h"
#include <QCommandLineParser>
#include <QDBusInterface>
#include <QDBusReply>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QResource>
#include <QTextStream>
#include <memory>
namespace {
const QString bridgeId = QStringLiteral("org.desktopmonitor.CyberdeckV2.Gnome");
const QString bridgePath = QStringLiteral("/org/desktopmonitor/CyberdeckV2/Gnome");
void printJson(const QJsonObject &value) { QTextStream(stdout) << QJsonDocument(value).toJson(QJsonDocument::Compact) << Qt::endl; }
QJsonObject bridgeStatus() {
    QDBusInterface bridge(bridgeId, bridgePath, bridgeId);
    bridge.setTimeout(2000);
    if (!bridge.isValid()) return {{"available", false}, {"error", "Enable the installed Cyberdeck v2 GNOME Shell extension for this account."}};
    QDBusReply<QString> reply = bridge.call(QStringLiteral("GetStatus"));
    if (!reply.isValid()) return {{"available", false}, {"error", "GNOME desktop bridge did not answer."}};
    return QJsonDocument::fromJson(reply.value().toUtf8()).object();
}
bool bridgeAction(const QString &action, QString &error) {
    QDBusInterface bridge(bridgeId, bridgePath, bridgeId);
    bridge.setTimeout(2000);
    if (!bridge.isValid()) { error = QStringLiteral("Enable the installed Cyberdeck v2 GNOME Shell extension, then start the desktop UI. No application window was opened."); return false; }
    QDBusReply<bool> reply = bridge.call(action);
    if (!reply.isValid() || !reply.value()) { error = QStringLiteral("GNOME bridge could not complete the request; check --check-session."); return false; }
    return true;
}
}
int main(int argc, char **argv) {
    QStringList args;
    for (int i=0; i<argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));
    const bool selfTest=args.contains("--self-test"), checkSession=args.contains("--check-session");
    const bool status=args.contains("--status"), stop=args.contains("--stop"), gnomeChild=args.contains("--gnome-shell");
    const bool simpleCli=args.contains("--help") || args.contains("-h") || args.contains("--version") || args.contains("-v") || args.contains("--font-license") || status || stop;
    DesktopPolicy::Facts facts;
    const QString session=qEnvironmentVariable("XDG_SESSION_TYPE");
    facts.wayland=session=="wayland" || (!qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && session!="x11") || gnomeChild;
    facts.x11=!facts.wayland && !qEnvironmentVariableIsEmpty("DISPLAY");
    facts.gnome=DesktopPolicy::isGnomeDesktop(qEnvironmentVariable("XDG_CURRENT_DESKTOP"));
    facts.layerShellCompiled=DM_HAVE_LAYER_SHELL;
    facts.trustedGnomeClient=gnomeChild && DesktopPolicy::validPrivateWaylandSocket(qgetenv("WAYLAND_SOCKET"));
    if (gnomeChild && !facts.trustedGnomeClient) { QTextStream(stderr) << "GNOME renderer requires its trusted Shell bridge.\n"; return 3; }
    WaylandProbeResult probe;
    if (!simpleCli && !selfTest && facts.wayland && !facts.gnome && !gnomeChild) { probe=probeWaylandDesktop(); facts.layerShellAvailable=probe.layerShell; }
    const auto selected=DesktopPolicy::select(facts);
    const bool renderer=!simpleCli && !checkSession && selected.backend!=DesktopPolicy::Backend::Unsupported && selected.backend!=DesktopPolicy::Backend::GnomeBridge;
    if (selfTest) { qputenv("QT_QPA_PLATFORM","offscreen"); qputenv("QT_QUICK_BACKEND","software"); qputenv("QSG_RENDER_LOOP","basic"); qputenv("QML_DISABLE_DISK_CACHE","1"); }
    else if (renderer && selected.backend==DesktopPolicy::Backend::LayerShell) {
        qputenv("QT_QPA_PLATFORM","wayland");
        prepareLayerShellDesktop();
    } else if (renderer && selected.backend==DesktopPolicy::Backend::GnomeClient) { qputenv("QT_QPA_PLATFORM","wayland"); qputenv("QT_WAYLAND_SHELL_INTEGRATION","xdg-shell"); }
    else if (renderer && selected.backend==DesktopPolicy::Backend::X11Desktop) qputenv("QT_QPA_PLATFORM","xcb");
    std::unique_ptr<QCoreApplication> app;
    if (selfTest || renderer) app=std::make_unique<QGuiApplication>(argc,argv); else app=std::make_unique<QCoreApplication>(argc,argv);
    QCoreApplication::setApplicationName(QStringLiteral("cyberdeck-v2")); QCoreApplication::setApplicationVersion(QStringLiteral("2.0.0"));
    if (qobject_cast<QGuiApplication*>(app.get())) QGuiApplication::setDesktopFileName(QStringLiteral("org.desktopmonitor.DesktopMonitorV2"));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Native desktop-attached Cyberdeck UI. No windowed-application mode."));
    parser.addHelpOption(); parser.addVersionOption();
    parser.addOption({"self-test","Validate desktop QML and companion protocols offscreen, without network probes."});
    parser.addOption({"font-license","Print the bundled JetBrains Mono license."});
    parser.addOption({"check-session","Report automatic native desktop integration and capabilities."});
    parser.addOption({"status","Report the current user's desktop HUD."});
    parser.addOption({"stop","Stop only the current user's v2 desktop HUD."});
    parser.addOption({"session","Start from the current graphical login session."});
    parser.addOption({"gnome-shell","Private renderer entry point for the trusted GNOME Shell bridge."});
    parser.process(*app);
    Q_INIT_RESOURCE(monitor_ui);
    if (parser.isSet("font-license")) { QFile file(QStringLiteral(":/DesktopMonitor/fonts/OFL.txt")); if (!file.open(QIODevice::ReadOnly)) return 1; QTextStream(stdout)<<QString::fromUtf8(file.readAll()); return 0; }
    if (checkSession) {
        QJsonObject result{{"backend",DesktopPolicy::name(selected.backend)},{"reason",selected.reason},{"layerShellCompiled",bool(DM_HAVE_LAYER_SHELL)},{"ordinaryWindowFallback",false}};
        if (!probe.error.isEmpty()) result.insert("probeDiagnostic",probe.error);
        if (selected.backend==DesktopPolicy::Backend::GnomeBridge) result.insert("gnomeBridge",bridgeStatus());
        printJson(result); return selected.backend==DesktopPolicy::Backend::Unsupported ? 3:0;
    }
    if (status || stop) {
        if (stop && facts.gnome && facts.wayland) {
            QString bridgeError;
            if (bridgeAction(QStringLiteral("Stop"),bridgeError)) { printJson({{"stopping",true}}); return 0; }
        }
        QString error; auto result=DesktopControl::request(stop?QByteArray("stop"):QByteArray("status"),error);
        if (error.isEmpty()) {
            if (status && facts.gnome && facts.wayland) result.insert("gnomeBridge",bridgeStatus());
            printJson(result); return 0;
        }
        if (facts.gnome && facts.wayland) {
            if (stop && bridgeAction(QStringLiteral("Stop"),error)) { printJson({{"stopping",true}}); return 0; }
            if (status) { printJson(bridgeStatus()); return 0; }
        }
        printJson({{"running",false},{"message",error}}); return 1;
    }
    if (!selfTest && selected.backend==DesktopPolicy::Backend::GnomeBridge) { QString error; if (bridgeAction(QStringLiteral("Start"),error)) return 0; QTextStream(stderr)<<error<<Qt::endl; return 3; }
    if (!selfTest && selected.backend==DesktopPolicy::Backend::Unsupported) { QTextStream(stderr)<<selected.reason<<Qt::endl; return 3; }
    AppModel model;
    if (selfTest) {
        QQmlEngine engine; bool warnings=false;
        QObject::connect(&engine,&QQmlEngine::warnings,app.get(),[&warnings]{warnings=true;});
        QQmlComponent component(&engine,QUrl(QStringLiteral("qrc:/DesktopMonitor/DeckContent.qml")));
        std::unique_ptr<QObject> root(component.createWithInitialProperties({{"appModel",QVariant::fromValue(static_cast<QObject*>(&model))}}));
        if (!root || warnings || !qobject_cast<QQuickItem*>(root.get()) || !root->property("fontResourceReady").toBool()) { QTextStream(stderr)<<"Installation self-test failed: desktop content or bundled fonts could not load.\n"; return 1; }
        InstallationCheck check([&](int code){
            if (warnings) { QTextStream(stderr)<<"Installation self-test failed: QML runtime warning.\n"; code=1; }
            else if (!code) QTextStream(stdout)<<"Installation self-test passed: desktop QML and four companion protocols; no network probes.\n";
            app->exit(code);
        }); check.start(); return app->exec();
    }
    qGuiApp->setQuitOnLastWindowClosed(false);
    DesktopHost host(model,selected.backend); DesktopControl control; QString error;
    if (!control.listen([&host]{return host.status();},error)) { QString existingError; auto existing=DesktopControl::request("status",existingError); if (existingError.isEmpty() && existing.value("running").toBool()) return 0; QTextStream(stderr)<<error<<Qt::endl; return 1; }
    QObject::connect(&host,&DesktopHost::failed,app.get(),[&](const QString &message){QTextStream(stderr)<<message<<Qt::endl; app->exit(1);});
    if (!host.start(error)) { QTextStream(stderr)<<error<<Qt::endl; return 1; }
    model.startHardware(); model.startDiskActivity(); model.startStorage(); model.startSensors(); model.startGpu(); model.startNetwork(); model.startWorkspace();
    QObject::connect(app.get(),&QCoreApplication::aboutToQuit,&model,[&model]{model.stopWorkspace();model.stopNetwork();model.stopGpu();model.stopSensors();model.stopStorage();model.stopDiskActivity();model.stopHardware();});
    return app->exec();
}
