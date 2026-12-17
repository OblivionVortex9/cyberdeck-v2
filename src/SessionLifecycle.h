#pragma once
#include "InstallManager.h"
#include <QJsonObject>
#include <QStringList>
#include <functional>
namespace SessionLifecycle {
using Options = InstallManager::Options;
using Result = InstallManager::Result;
struct Runtime {
    std::function<Result(const Options &)> checkSession;
    std::function<QJsonObject(QString *error)> inspect;
    std::function<Result(const QStringList &arguments)> systemctl;
    std::function<Result()> stop;
    std::function<Result(const QString &action)> bridge;
    std::function<void(int milliseconds)> wait;
    std::function<Result(const Options &)> revertTaskbar;
};
struct Pause { bool restart = false; };
Result start(const Options &options = {}, const Runtime &runtime = {});
Result pause(const Options &options, Pause *paused, const Runtime &runtime = {});
Result resume(const Options &options, const Pause &paused, const Runtime &runtime = {});
Result install(const QString &stagedTree, const Options &options = {}, const Runtime &runtime = {});
Result uninstall(const Options &options = {}, const Runtime &runtime = {});
}
