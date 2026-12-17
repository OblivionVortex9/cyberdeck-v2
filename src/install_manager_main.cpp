#include "InstallManager.h"
#include "PlasmaActivation.h"
#include "GnomeActivation.h"
#include "SessionLifecycle.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("desktop-monitor-manage"));
    QCoreApplication::setApplicationVersion(QStringLiteral("2.0.0"));
    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Install or uninstall the desktop-attached v2 HUD for the current Linux user."));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("command"), QStringLiteral("install, uninstall, session-start; taskbar-plan, taskbar-status, activate-taskbar, revert-taskbar; plasma-plan, plasma-status, activate-plasma, revert-plasma; gnome-plan, gnome-status, activate-gnome, activate-gnome-bridge, revert-gnome"));
    parser.addOption({QStringLiteral("from"), QStringLiteral("CMake-staged payload tree (install only)."), QStringLiteral("directory")});
    parser.addOption({QStringLiteral("prefix"), QStringLiteral("Absolute private installation prefix."), QStringLiteral("directory")});
    parser.addOption({QStringLiteral("data-home"), QStringLiteral("Absolute XDG data directory for Plasma packages, optional GNOME integration and legacy migration."), QStringLiteral("directory")});
    parser.addOption({QStringLiteral("config-home"), QStringLiteral("Absolute XDG config directory for session autostart."), QStringLiteral("directory")});
    parser.addOption({QStringLiteral("files-only"), QStringLiteral("Only install/remove owned files; do not contact a desktop session.")});
    parser.addOption({QStringLiteral("manage-session"), QStringLiteral("Coordinate an owned renderer before replacing installation files (install only).")});
    parser.process(app);
    const QStringList args = parser.positionalArguments();
    if (args.size() != 1 || !QStringList{QStringLiteral("install"),QStringLiteral("uninstall"),QStringLiteral("session-start"),QStringLiteral("plasma-plan"),
        QStringLiteral("plasma-status"),QStringLiteral("activate-plasma"),QStringLiteral("revert-plasma"),QStringLiteral("gnome-plan"),QStringLiteral("gnome-status"),
        QStringLiteral("activate-gnome"),QStringLiteral("activate-gnome-bridge"),QStringLiteral("revert-gnome"),QStringLiteral("taskbar-plan"),QStringLiteral("taskbar-status"),
        QStringLiteral("activate-taskbar"),QStringLiteral("revert-taskbar")}.contains(args.first()))
        parser.showHelp(2);
    InstallManager::Options options{parser.value(QStringLiteral("prefix")), parser.value(QStringLiteral("data-home")),
                                    parser.value(QStringLiteral("config-home"))};
    const bool installing = args.first() == QStringLiteral("install");
    if ((installing && !parser.isSet(QStringLiteral("from"))) || (!installing && parser.isSet(QStringLiteral("from")))) {
        QTextStream(stderr) << "Only install requires --from STAGED_TREE. Other commands must omit --from.\n";
        return 2;
    }
    const bool filesOnly = parser.isSet(QStringLiteral("files-only"));
    const bool manageSession = parser.isSet(QStringLiteral("manage-session"));
    if ((manageSession && (!installing || filesOnly))
        || (filesOnly && !installing && args.first() != QStringLiteral("uninstall"))) {
        QTextStream(stderr) << "--manage-session is install-only; --files-only is install/uninstall-only.\n";
        return 2;
    }
    if (!installing && options.prefix.isEmpty()) {
        const QDir bin(QCoreApplication::applicationDirPath());
        const QString candidate = QFileInfo(bin.absolutePath()).absolutePath();
        if (bin.dirName() == QStringLiteral("bin") && QFileInfo::exists(InstallManager::manifestPath(candidate)))
            options.prefix = candidate;
    }
    InstallManager::Result result;
    const bool gnome=InstallManager::isGnomeDesktop(qEnvironmentVariable("XDG_CURRENT_DESKTOP"));
    if (installing) result = manageSession
        ? SessionLifecycle::install(parser.value(QStringLiteral("from")), options)
        : InstallManager::install(parser.value(QStringLiteral("from")), options);
    else if (args.first()==QStringLiteral("session-start")) result=SessionLifecycle::start(options);
    else if (args.first()==QStringLiteral("uninstall")) result=filesOnly ? InstallManager::uninstall(options) : SessionLifecycle::uninstall(options);
    else if (args.first()==QStringLiteral("plasma-plan")) result=PlasmaActivation::plan(options);
    else if (args.first()==QStringLiteral("plasma-status")) result=PlasmaActivation::status(options);
    else if (args.first()==QStringLiteral("activate-plasma")) result=PlasmaActivation::activate(options);
    else if (args.first()==QStringLiteral("revert-plasma")) result=PlasmaActivation::revert(options);
    else if (args.first()==QStringLiteral("gnome-plan")) result=GnomeActivation::plan(options);
    else if (args.first()==QStringLiteral("gnome-status")) result=GnomeActivation::status(options);
    else if (args.first()==QStringLiteral("activate-gnome")) result=GnomeActivation::activate(options);
    else if (args.first()==QStringLiteral("activate-gnome-bridge")) result=GnomeActivation::activateBridgeOnly(options);
    else if (args.first()==QStringLiteral("revert-gnome")) result=GnomeActivation::revert(options);
    else if (args.first()==QStringLiteral("taskbar-plan")) result=gnome ? GnomeActivation::plan(options) : PlasmaActivation::plan(options);
    else if (args.first()==QStringLiteral("taskbar-status")) result=gnome ? GnomeActivation::status(options) : PlasmaActivation::status(options);
    else if (args.first()==QStringLiteral("activate-taskbar")) result=gnome ? GnomeActivation::activate(options) : PlasmaActivation::activate(options);
    else {
        result=gnome ? GnomeActivation::revert(options) : PlasmaActivation::revert(options);
        if (result.ok) {
            const auto other=gnome ? PlasmaActivation::revert(options) : GnomeActivation::revert(options);
            if (!other.ok) result=other;
        }
    }
    QTextStream(result.ok ? stdout : stderr) << result.message << '\n';
    if (!result.ok) return 1;
    if ((args.first()==QStringLiteral("activate-gnome") || args.first()==QStringLiteral("activate-gnome-bridge") || args.first()==QStringLiteral("activate-taskbar") || args.first()==QStringLiteral("session-start"))
        && QJsonDocument::fromJson(result.message.toUtf8()).object().value(QStringLiteral("pendingLogin")).toBool()) return 4;
    if ((args.first()==QStringLiteral("plasma-plan") || args.first()==QStringLiteral("gnome-plan") || args.first()==QStringLiteral("taskbar-plan"))
        && !QJsonDocument::fromJson(result.message.toUtf8()).object().value(QStringLiteral("supported")).toBool()) return 3;
    return 0;
}
