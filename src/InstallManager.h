#pragma once

#include <QString>
#include <QStringList>
#include <functional>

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
QString serviceName();
QString servicePath(const QString &configHome);
QString serviceUnit(const Options &options);
Result install(const QString &stagedTree, const Options &options = {},
               const std::function<Result()> &beforeWrite = {});
Result uninstall(const Options &options = {});
Result verifyRuntimeInstallation(const Options &options, Options *resolvedOptions,
                                 bool *ownedService = nullptr);
// Read-only verification shared by the opt-in desktop activation helper.
Result verifyInstallation(const Options &options, Options *resolvedOptions);
Result verifyGnomeInstallation(const Options &options, Options *resolvedOptions);
Result resolveOptions(const Options &options, Options *resolvedOptions);

} // namespace InstallManager
