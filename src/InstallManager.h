#pragma once

#include <QString>
#include <QStringList>

namespace InstallManager {

struct Options {
    QString prefix;
    QString dataHome;
    QString configHome;
};

struct Result {
    bool ok = false;
    QString message;
};

QString applicationId();
QString defaultPrefix(const QString &home);
QString defaultDataHome(const QString &home, const QString &xdgDataHome);
QString defaultConfigHome(const QString &home, const QString &xdgConfigHome);
QString gnomeExtensionId();
QString plasmaThemeId();
QString plasmaPanelTemplateId();
bool isGnomeDesktop(const QString &desktop);
QStringList payloadPaths();
QStringList plasmaPayloadPaths();
QStringList gnomePayloadPaths();
QString manifestPath(const QString &prefix);
QString launcherPath(const QString &configHome);
QString legacyLauncherPath(const QString &dataHome);
QString gnomeExtensionPath(const QString &dataHome);
QString plasmaThemePath(const QString &dataHome);
QString plasmaPanelTemplatePath(const QString &dataHome);
QString desktopEntry(const QString &prefix);
Result install(const QString &stagedTree, const Options &options = {});
Result uninstall(const Options &options = {});
// Read-only verification shared by the opt-in desktop activation helper.
Result verifyInstallation(const Options &options, Options *resolvedOptions);
Result verifyGnomeInstallation(const Options &options, Options *resolvedOptions);
Result resolveOptions(const Options &options, Options *resolvedOptions);

} // namespace InstallManager
