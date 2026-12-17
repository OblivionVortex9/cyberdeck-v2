#pragma once

#include "InstallManager.h"
#include <QHash>
#include <QJsonObject>
#include <functional>

namespace GnomeActivation {
struct ExtensionInfo {
    bool found = false;
    bool enabled = false;
    bool canChange = false;
    int state = 0;
    int version = 0;
    QString path;
    QString error;
};
struct Snapshot {
    bool supported = false;
    QString reason;
    QString version;
    bool userExtensionsEnabled = false;
    QHash<QString,ExtensionInfo> extensions;
    bool bridgeAvailable = false;
    QJsonObject bridgeStatus;
};
struct Runtime {
    std::function<InstallManager::Result(const InstallManager::Options &, Snapshot *)> inspect;
    std::function<InstallManager::Result(const QString &uuid, bool enabled)> setEnabled;
    std::function<InstallManager::Result()> reloadTaskbar;
    std::function<void(int milliseconds)> wait;
};
QString receiptPath(const QString &prefix);
QString preferencesPath(const QString &configHome);
QString dockLedgerPath(const QString &configHome);
QString retryAutostartPath(const QString &configHome);
QStringList knownDockIds();
InstallManager::Result plan(const InstallManager::Options &options = {}, const Runtime &runtime = {});
InstallManager::Result status(const InstallManager::Options &options = {}, const Runtime &runtime = {});
InstallManager::Result activate(const InstallManager::Options &options = {}, const Runtime &runtime = {});
InstallManager::Result activateBridgeOnly(const InstallManager::Options &options = {}, const Runtime &runtime = {});
InstallManager::Result revert(const InstallManager::Options &options = {}, const Runtime &runtime = {});
} // namespace GnomeActivation
