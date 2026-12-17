#include "AppModel.h"
#include "DeckTestHost.h"
#include "HardwareModel.h"
#include "StorageModel.h"
#include "DiskActivityModel.h"
#include "SensorModel.h"
#include "GpuModel.h"
#include "NetworkModel.h"
#include "WorkspaceModel.h"
#include "VpnModel.h"
#include "VpnSnapshot.h"

#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlError>
#include <QQuickWindow>
#include <QQuickItem>
#include <QResource>
#include <QSaveFile>
#include <QSize>
#include <QStringList>
#include <QTest>
#include <QTextStream>
#include <QUrl>
#include <QVariant>

#include <array>
#include <cstdlib>
#include <memory>

namespace {
struct Capture
{
    const char *name;
    QSize size;
    QImage image;
};

struct HardwareSession
{
    AppModel &model;
    bool started = false;
    bool network = false;

    void start()
    {
        model.startHardware();
        model.startStorage();
        model.startDiskActivity();
        model.startSensors();
        model.startGpu();
        model.startWorkspace();
        if (network) model.startNetwork();
        started = true;
    }

    void stop()
    {
        if (started) {
            model.stopWorkspace();
            model.stopNetwork();
            model.stopGpu();
            model.stopSensors();
            model.stopDiskActivity();
            model.stopStorage();
            model.stopHardware();
            started = false;
        }
    }

    ~HardwareSession() { stop(); }
};

int fail(const QString &message)
{
    QTextStream(stderr) << message << Qt::endl;
    return EXIT_FAILURE;
}

QQuickItem *visualItem(QQuickItem *parent, const QString &name)
{
    if (parent->objectName() == name) return parent;
    for (auto *child : parent->childItems()) if (auto *found = visualItem(child, name)) return found;
    return nullptr;
}

void hardwareFixture(AppModel &model)
{
    const auto now = QDateTime::currentDateTimeUtc();
    SystemSnapshot system; system.sequence = 1; system.collectedAtUtc = now;
    system.cpu = {true, 18.5, {}}; system.memory = {true, 50.0, {}};
    system.memoryTotalBytes = 8ULL * 1024 * 1024 * 1024; system.memoryAvailableBytes = 4ULL * 1024 * 1024 * 1024;
    qobject_cast<HardwareModel *>(model.hardwareModel())->applySnapshot(system);
    StorageSnapshot storage; storage.sequence = 1; storage.collectedAtUtc = now;
    storage.system.available = true; storage.system.percentage = 100; storage.system.mountPoint = QStringLiteral("/");
    storage.system.device = "fixture-device"; storage.system.fileSystemType = "ext4";
    storage.system.totalBytes = 1000000000; storage.system.freeBytes = 0; storage.system.availableBytes = 0;
    storage.home = storage.system; storage.home.mountPoint = QStringLiteral("/fixture-home"); storage.home.device = "fixture-home-device";
    qobject_cast<StorageModel *>(model.storageModel())->applySnapshot(storage);
    DiskActivitySnapshot activity; activity.sequence = 1; activity.collectedAtUtc = now; activity.sampleWindowMs = 1000;
    activity.summary = QStringLiteral("Injected whole-disk activity fixture; not capacity");
    activity.readings = {{QStringLiteral("fixture-disk"), QStringLiteral("Example whole disk (fixture)"), true, 23.78,
                          QStringLiteral("Injected busy time, not storage capacity or live hardware")},
                         {QStringLiteral("fixture-disk-1"), QStringLiteral("Second whole disk (fixture)"), true, .4,
                          QStringLiteral("Injected second-disk busy time")}};
    qobject_cast<DiskActivityModel *>(model.diskActivityModel())->applySnapshot(activity);
    GpuSnapshot gpu; gpu.sequence = 1; gpu.collectedAtUtc = now;
    gpu.readings.append({QStringLiteral("fixture-gpu"), QStringLiteral("Example graphics adapter 0 (fixture)"), true, 12.5, QStringLiteral("Injected fixture; not live hardware")});
    gpu.readings.append({QStringLiteral("fixture-gpu-1"), QStringLiteral("Example graphics adapter 1 (fixture)"), true, 7.0, QStringLiteral("Injected fixture; not live hardware")});
    qobject_cast<GpuModel *>(model.gpuModel())->applySnapshot(gpu);
    SensorSnapshot sensors; sensors.sequence = 1; sensors.collectedAtUtc = now;
    for (int i = 0; i < 10; ++i) {
        RawSensorReading reading; reading.itemKey = QStringLiteral("fixture-%1").arg(i);
        reading.driver = QStringLiteral("fixture-driver"); reading.label = QStringLiteral("Example sensor %1 (fixture)").arg(i);
        if (i == 0) { reading.driver = QStringLiteral("k10temp"); reading.label = QStringLiteral("Tdie"); }
        if (i == 1) { reading.driver = QStringLiteral("amdgpu"); reading.label = QStringLiteral("edge"); }
        if (i == 2) { reading.driver = QStringLiteral("iwlwifi"); reading.label = QStringLiteral("temp"); }
        reading.kind = i >= 8 ? QStringLiteral("fan") : QStringLiteral("temperature");
        reading.source = QStringLiteral("Injected fixture; not a physical reading"); reading.available = true;
        reading.rawValue = i >= 8 ? 2400 + i * 10 : 42000 + i * 1000; sensors.readings.append(reading);
    }
    qobject_cast<SensorModel *>(model.sensorModel())->applySnapshot(sensors);
}

void populatedFixture(AppModel &model)
{
    hardwareFixture(model);
    const auto now = QDateTime::currentDateTimeUtc();
    WorkspaceSnapshot workspace; workspace.sequence = 1; workspace.collectedAtUtc = now;
    workspace.userAvailable = workspace.deviceAvailable = workspace.uptimeAvailable = true;
    workspace.displayName = QStringLiteral("Example user"); workspace.username = QStringLiteral("example-user");
    workspace.deviceName = QStringLiteral("example-workstation"); workspace.uptimeSeconds = 13500;
    workspace.userDetail = workspace.deviceDetail = workspace.uptimeDetail = QStringLiteral("Injected layout fixture");
    auto *workspaceModel = qobject_cast<WorkspaceModel *>(model.workspaceModel());
    workspaceModel->applySnapshot(workspace);
    workspaceModel->updateClock(QDateTime::fromString(QStringLiteral("2025-01-01T12:34:56Z"), Qt::ISODate));
    NetworkSnapshot network; network.sequence = 1; network.collectedAtUtc = now; network.defaultIndex = 7;
    network.summary = QStringLiteral("Injected local network fixture");
    network.interfaces.append({QStringLiteral("fixture-local"), QStringLiteral("Example adapter"), QStringLiteral("192.0.2.24"),
        QStringLiteral("Injected fixture adapter"), 7, true});
    for (int i = 0; i < 2; ++i) {
        NetworkHealthReading health;
        health.itemKey = i == 0 ? QStringLiteral("local") : QStringLiteral("internet");
        health.displayName = i == 0 ? QStringLiteral("Local") : QStringLiteral("Internet");
        health.target = i == 0 ? QStringLiteral("192.0.2.1") : QStringLiteral("198.51.100.1");
        health.statusText = QStringLiteral("Reachable"); health.statusTone = QStringLiteral("#39ff88");
        health.latencyText = i == 0 ? QStringLiteral("6.2 ms") : QStringLiteral("24.8 ms"); health.latencyTone = health.statusTone;
        health.lossText = QStringLiteral("0.0%"); health.lossTone = health.statusTone;
        health.disconnectsText = QString::number(i + 1); health.lastSuccessText = QStringLiteral("12:34:50 · 6s ago");
        health.detail = QStringLiteral("Injected connection check; no probe was sent"); network.health.append(health);
    }
    auto *networkModel = qobject_cast<NetworkModel *>(model.networkModel()); networkModel->applySnapshot(network);
    VpnSnapshot vpn; vpn.sequence = 1; vpn.observedAtUtc = now;
    vpn.summary = QStringLiteral("1 VPN connection · 7 peers (fixture)"); vpn.detail = QStringLiteral("Injected layout inventory; not actual VPN state");
    for (int i = 0; i < 8; ++i) {
        VpnReading reading; reading.itemKey = QStringLiteral("fixture-vpn-%1").arg(i);
        reading.displayName = i == 0 ? QStringLiteral("Example VPN self") : QStringLiteral("Example peer %1").arg(i);
        reading.addresses = QStringLiteral("203.0.113.%1").arg(i + 1); reading.provider = QStringLiteral("Tailscale");
        reading.entryKind = i == 0 ? QStringLiteral("self") : QStringLiteral("peer");
        reading.connected = i < 4; reading.statusText = reading.connected ? QStringLiteral("Online") : QStringLiteral("Offline");
        reading.statusTone = reading.connected ? QStringLiteral("#39ff88") : QStringLiteral("#9bb5c8");
        reading.detail = QStringLiteral("Injected VPN fixture"); vpn.readings.append(reading);
    }
    networkModel->vpnModel()->applySnapshot(vpn);
}
}

int main(int argc, char *argv[])
{
    // This tool always renders privately, even when called from a desktop shell.
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QUICK_BACKEND", "software");
    qputenv("QSG_RENDER_LOOP", "basic");
    qputenv("QML_DISABLE_DISK_CACHE", "1");
    qputenv("QT_SCALE_FACTOR", "1");
    qputenv("QT_SCREEN_SCALE_FACTORS", "1");

    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QCoreApplication::setApplicationName(QStringLiteral("desktop-monitor-v2"));
    QCoreApplication::setApplicationVersion(QStringLiteral("2.0.0"));
    const bool network = argc == 3 && QString::fromLocal8Bit(argv[2]) == QStringLiteral("--live-network");
    const bool live = network || (argc == 3 && QString::fromLocal8Bit(argv[2]) == QStringLiteral("--live"));
    const bool fixture = argc == 3 && QString::fromLocal8Bit(argv[2]) == QStringLiteral("--fixture");
    if (argc != 2 && !live && !fixture) {
        return fail(QStringLiteral("Usage: monitor_capture OUTPUT_DIRECTORY [--live|--live-network|--fixture]"));
    }
    QDir output(QString::fromLocal8Bit(argv[1]));
    if (!QDir().mkpath(output.absolutePath())) {
        return fail(QStringLiteral("Cannot create capture directory: ") + output.absolutePath());
    }

    Q_INIT_RESOURCE(monitor_ui);
    initializeDeckTestHost();
    AppModel model;
    QStringList warnings;
    auto engine = std::make_unique<QQmlApplicationEngine>();
    // Stop the worker before engine teardown on both normal and error paths.
    HardwareSession hardwareSession{model};
    hardwareSession.network = network;
    QObject::connect(engine.get(), &QQmlEngine::warnings, &app,
                     [&warnings](const QList<QQmlError> &errors) {
        for (const QQmlError &error : errors) {
            warnings.append(error.toString());
        }
    });
    auto *hardware = qobject_cast<HardwareModel *>(model.hardwareModel());
    if (!hardware) {
        return fail(QStringLiteral("The application hardware model is unavailable."));
    }
    auto *storage = qobject_cast<StorageModel *>(model.storageModel());
    if (!storage) {
        return fail(QStringLiteral("The application storage model is unavailable."));
    }
    auto *activity = qobject_cast<DiskActivityModel *>(model.diskActivityModel());
    auto *sensors = qobject_cast<SensorModel *>(model.sensorModel());
    auto *gpu = qobject_cast<GpuModel *>(model.gpuModel());
    auto *networkModel = qobject_cast<NetworkModel *>(model.networkModel());
    auto *workspace = qobject_cast<WorkspaceModel *>(model.workspaceModel());
    if (!activity || !sensors || !gpu || !networkModel || !workspace) return fail(QStringLiteral("A monitoring model is unavailable."));
    const auto availableReadings = [hardware]() {
        int available = 0;
        for (int row = 0; row < hardware->rowCount(); ++row) {
            if (hardware->data(hardware->index(row), HardwareModel::AvailableRole).toBool()) {
                ++available;
            }
        }
        return available;
    };
    const auto availableStorageReadings = [storage]() {
        int available = 0;
        for (int row = 0; row < storage->rowCount(); ++row) {
            if (storage->data(storage->index(row), StorageModel::AvailableRole).toBool()) {
                ++available;
            }
        }
        return available;
    };
    if (live) {
        hardwareSession.start();
        QElapsedTimer startupDeadline;
        startupDeadline.start();
        while ((availableReadings() < 2 || !storage->hasSnapshot() || !sensors->hasSnapshot()
                || !gpu->hasSnapshot() || !workspace->hasSnapshot()
                || (network && !networkModel->hasSnapshot()))
               && warnings.isEmpty() && startupDeadline.elapsed() < 5000) {
            QTest::qWait(20);
        }
    }
    if (fixture) populatedFixture(model);
    if (!warnings.isEmpty()) {
        return fail(QStringLiteral("Hardware startup warnings:\n") + warnings.join(QLatin1Char('\n')));
    }
    QTextStream(stdout) << "Capture mode: " << (fixture ? "INJECTED FIXTURES, NOT LIVE DATA" : live ? "live" : "inactive")
                        << "; available hardware readings: " << availableReadings() << "/2; "
                        << hardware->summary() << "; available storage readings: "
                        << availableStorageReadings() << '/' << storage->rowCount() << "; "
                        << storage->summary() << "; disk activity: "
                        << (activity->aggregateAvailable() ? activity->aggregatePercentage().toString() + QLatin1Char('%') : QStringLiteral("N/A"))
                        << "; sensors: " << sensors->rowCount()
                        << "; GPU adapters: " << gpu->rowCount()
                        << "; network: " << (fixture ? "fixture" : network ? "live" : "inactive")
                        << "; workspace: " << (fixture ? "fixture" : live ? "live" : "inactive")
                        << "; identity: redacted" << Qt::endl;
    engine->setInitialProperties({{QStringLiteral("appModel"),
                                 QVariant::fromValue(static_cast<QObject *>(&model))},
                                 {QStringLiteral("redactIdentity"), true}});
    engine->load(QUrl(QStringLiteral("qrc:/DesktopMonitorTests/DeckTestWindow.qml")));
    if (engine->rootObjects().size() != 1) {
        return fail(QStringLiteral("Expected one test-only host for shared desktop content.\n") + warnings.join(QLatin1Char('\n')));
    }
    auto *window = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
    if (!window) {
        return fail(QStringLiteral("The verification host root is not a QQuickWindow."));
    }
    QObject::connect(window, &QQuickWindow::sceneGraphError, &app,
                     [&warnings](QQuickWindow::SceneGraphError, const QString &message) {
        warnings.append(message);
    });

    std::array<Capture, 5> captures{{
        {"overview.png", QSize(1920, 1036), {}},
        {"wide.png", QSize(1280, 800), {}},
        {"narrow.png", QSize(390, 844), {}},
        {"compact.png", QSize(800, 600), {}},
        {"hardware-details-fixture.png", QSize(1280, 800), {}}
    }};
    for (std::size_t index = 0; index + 1 < captures.size(); ++index) {
        Capture &capture = captures[index];
        window->resize(capture.size);
        window->show();
        window->requestUpdate();
        if (!QTest::qWaitForWindowExposed(window, 3000)) {
            return fail(QStringLiteral("Offscreen window was not exposed for ") + QLatin1String(capture.name));
        }
        QString settlingFailure;
        if (!waitForDeckLayout(window, &settlingFailure)) return fail(settlingFailure);
        QElapsedTimer deadline;
        deadline.start();
        do {
            QTest::qWait(20);
            capture.image = window->grabWindow();
        } while ((capture.image.isNull() || capture.image.size() != capture.size)
                 && warnings.isEmpty() && deadline.elapsed() < 3000);
        if (!warnings.isEmpty()) {
            return fail(QStringLiteral("QML/rendering warnings:\n") + warnings.join(QLatin1Char('\n')));
        }
        if (window->size() != capture.size || capture.image.isNull()
                || capture.image.size() != capture.size) {
            return fail(QStringLiteral("Capture did not produce the requested size for ")
                        + QLatin1String(capture.name));
        }
    }
    hardwareSession.stop();
    window->close();
    QCoreApplication::processEvents();
    engine.reset();
    // Expanded public previews use a fresh model with injected hardware only;
    // no live filesystem paths or device identity can enter this image.
    AppModel fixtureModel; hardwareFixture(fixtureModel);
    engine = std::make_unique<QQmlApplicationEngine>();
    QObject::connect(engine.get(), &QQmlEngine::warnings, &app, [&warnings](const QList<QQmlError> &errors) {
        for (const auto &error : errors) warnings.append(error.toString());
    });
    auto &expanded = captures.back();
    engine->setInitialProperties({{QStringLiteral("appModel"), QVariant::fromValue(static_cast<QObject *>(&fixtureModel))},
        {QStringLiteral("redactIdentity"), true}, {QStringLiteral("width"), expanded.size.width()}, {QStringLiteral("height"), expanded.size.height()}});
    engine->load(QUrl(QStringLiteral("qrc:/DesktopMonitorTests/DeckTestWindow.qml")));
    if (engine->rootObjects().size() != 1) return fail(QStringLiteral("Fixture details host failed to load."));
    window = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
    if (!window || !waitForDeckLayout(window)) return fail(QStringLiteral("Fixture overview failed to settle."));
    auto *deck = visualItem(window->contentItem(), QStringLiteral("desktopMonitorContent"));
    if (!deck) deck = visualItem(window->contentItem(), QStringLiteral("deckTestContent"));
    auto *button = visualItem(window->contentItem(), QStringLiteral("hardwareViewAllButton"));
    if (!deck || !button || !QMetaObject::invokeMethod(deck, "openDetails", Q_ARG(QVariant, QStringLiteral("hardware")),
        Q_ARG(QVariant, QVariant::fromValue(static_cast<QObject *>(button)))) || !waitForDetailsLayout(window))
        return fail(QStringLiteral("Fixture hardware details failed to open."));
    expanded.image = window->grabWindow();
    if (expanded.image.isNull() || expanded.image.size() != expanded.size) return fail(QStringLiteral("Fixture details capture failed."));
    QTextStream(stdout) << "Expanded hardware capture: injected fixtures only; no live home/device paths." << Qt::endl;
    window->close(); QCoreApplication::processEvents(); engine.reset();
    if (!warnings.isEmpty()) {
        return fail(QStringLiteral("QML shutdown warnings:\n") + warnings.join(QLatin1Char('\n')));
    }
    for (const Capture &capture : captures) {
        const QString path = output.filePath(QLatin1String(capture.name));
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || !capture.image.save(&file, "PNG") || !file.commit()) {
            return fail(QStringLiteral("Cannot save PNG: ") + path);
        }
        QTextStream(stdout) << path << " (" << capture.image.width() << 'x'
                            << capture.image.height() << ')' << Qt::endl;
    }
    return EXIT_SUCCESS;
}
