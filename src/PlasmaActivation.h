#pragma once

#include "InstallManager.h"
#include <QByteArray>
#include <functional>

namespace PlasmaActivation {
struct CommandResult {
    bool ok = false;
    QByteArray output;
    QString error;
};
// Tests supply a fully isolated native runtime. No CLI option bypasses session
// checks or changes tool paths; production uses bounded native operations.
struct Runtime {
    std::function<InstallManager::Result(const InstallManager::Options &)> checkSession;
    std::function<CommandResult(const QString &, const QStringList &)> run;
    std::function<QStringList()> dataLocations;
    std::function<InstallManager::Result()> waitForShell;
};
QString shellPackageId();
QString receiptPath(const QString &prefix);
InstallManager::Result plan(const InstallManager::Options &options = {}, const Runtime &runtime = {});
InstallManager::Result activate(const InstallManager::Options &options = {}, const Runtime &runtime = {});
InstallManager::Result status(const InstallManager::Options &options = {}, const Runtime &runtime = {});
InstallManager::Result revert(const InstallManager::Options &options = {}, const Runtime &runtime = {});
} // namespace PlasmaActivation
