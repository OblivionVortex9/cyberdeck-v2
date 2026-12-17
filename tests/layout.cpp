#include "AppModel.h"
#include "DeckTestHost.h"
#include "HardwareModel.h"
#include "StorageModel.h"
#include "DiskActivityModel.h"
#include "SensorModel.h"
#include "SensorProbe.h"
#include "GpuModel.h"
#include "NetworkModel.h"
#include "WorkspaceModel.h"
#include "VpnModel.h"
#include "VpnSnapshot.h"
#include <QElapsedTimer>

#include <QFont>
#include <QFontInfo>
#include <QColor>
#include <QGuiApplication>
#include <QImage>
#include <QMetaEnum>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlProperty>
#include <QQuickItem>
#include <QQuickWindow>
#include <QResource>
#include <QRawFont>
#include <QSignalSpy>
#include <QSize>
#include <QRegularExpression>
#include <QTest>
#include <QUrl>
#include <QVariant>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <limits>
#include <functional>

namespace {
constexpr qreal tolerance = 2.0;
constexpr std::array<const char *, 4> panelNames = {
    "uplinkPanel", "workspacePanel", "hardwarePanel", "connectionHealthPanel"};
constexpr std::array<const char *, 2> hardwareRows = {"previewHardware_cpu", "previewHardware_memory"};

QQuickItem *visualItem(QQuickItem *parent, const QString &name)
{
    if (parent->objectName() == name) {
        return parent;
    }
    for (auto *child : parent->childItems()) {
        if (auto *found = visualItem(child, name)) {
            return found;
        }
    }
    return nullptr;
}

QQuickItem *item(QObject *parent, const char *name)
{
    if (!parent) return nullptr;
    auto *root = qobject_cast<QQuickItem *>(parent);
    if (auto *window = qobject_cast<QQuickWindow *>(parent)) {
        root = window->contentItem();
    }
    return root ? visualItem(root, QString::fromLatin1(name))
                : parent->findChild<QQuickItem *>(QString::fromLatin1(name));
}

void visualValues(QQuickItem *parent, QList<QQuickItem *> &values)
{
    if (parent->objectName() == QStringLiteral("metricValue")) {
        values.append(parent);
    }
    for (auto *child : parent->childItems()) {
        visualValues(child, values);
    }
}

struct Scene {
    AppModel model;
    std::unique_ptr<QQmlApplicationEngine> engine = std::make_unique<QQmlApplicationEngine>();
    QSignalSpy warnings{engine.get(), &QQmlEngine::warnings};
    QQuickWindow *window = nullptr;

    bool load(const QSize &size)
    {
        // Deterministic layout data, injected only in the test process.
        auto *workspace = qobject_cast<WorkspaceModel *>(model.workspaceModel());
        WorkspaceSnapshot workspaceSample;
        workspaceSample.sequence = 1;
        workspaceSample.collectedAtUtc = QDateTime::currentDateTimeUtc();
        workspaceSample.userAvailable = workspaceSample.deviceAvailable = workspaceSample.uptimeAvailable = true;
        workspaceSample.displayName = QStringLiteral("Fixture User <b>& Ω");
        workspaceSample.username = QStringLiteral("fixture-user");
        workspaceSample.userDetail = QStringLiteral("Injected account record for layout testing");
        workspaceSample.deviceName = QStringLiteral("fixture-device");
        workspaceSample.deviceDetail = QStringLiteral("Injected device name");
        workspaceSample.uptimeSeconds = 183845;
        workspaceSample.uptimeDetail = QStringLiteral("Injected system uptime");
        workspace->applySnapshot(workspaceSample);
        workspace->updateClock(QDateTime::fromString(QStringLiteral("2024-12-31T23:59:59Z"), Qt::ISODate));
        auto *network = qobject_cast<NetworkModel *>(model.networkModel());
        NetworkSnapshot networkSample;
        networkSample.sequence = 1;
        networkSample.collectedAtUtc = QDateTime::currentDateTimeUtc();
        networkSample.summary = QStringLiteral("Fixture network inventory");
        networkSample.interfaces.append({QStringLiteral("workstation"), QStringLiteral("Example connection"),
            QStringLiteral("192.0.2.24"), QStringLiteral("Interface reported by the test fixture"), 1, true});
        for (const auto &key : {QStringLiteral("local"), QStringLiteral("internet")}) {
            NetworkHealthReading health; health.itemKey = key; health.displayName = key;
            health.target = key == QStringLiteral("local") ? QStringLiteral("192.0.2.1") : QStringLiteral("198.51.100.1");
            health.statusText = QStringLiteral("Reachable"); health.statusTone = QStringLiteral("#39ff88");
            health.latencyText = QStringLiteral("8.0 ms"); health.latencyTone = health.statusTone;
            health.lossText = QStringLiteral("0.0%"); health.lossTone = health.statusTone;
            health.disconnectsText = QStringLiteral("0"); health.lastSuccessText = QStringLiteral("Fixture check");
            health.detail = QStringLiteral("Injected health fixture"); networkSample.health.append(health);
        }
        network->applySnapshot(networkSample);
        auto *gpu = qobject_cast<GpuModel *>(model.gpuModel());
        GpuSnapshot gpuSample;
        gpuSample.sequence = 1;
        gpuSample.collectedAtUtc = QDateTime::currentDateTimeUtc();
        gpuSample.readings.append({QStringLiteral("fixture-gpu"), QStringLiteral("Example graphics adapter"), true, 12.345, QStringLiteral("Test fixture")});
        gpu->applySnapshot(gpuSample);
        auto *sensors = qobject_cast<SensorModel *>(model.sensorModel());
        SensorSnapshot sensorSample;
        sensorSample.sequence = 1;
        sensorSample.collectedAtUtc = QDateTime::currentDateTimeUtc();
        RawSensorReading temperature;
        temperature.itemKey = QStringLiteral("fixture-cpu");
        temperature.driver = QStringLiteral("k10temp");
        temperature.label = QStringLiteral("Processor sensor");
        temperature.kind = QStringLiteral("temperature");
        temperature.source = QStringLiteral("Test fixture");
        temperature.available = true;
        temperature.rawValue = 52000;
        sensorSample.readings.append(temperature);
        sensors->applySnapshot(sensorSample);
        engine->setInitialProperties({{QStringLiteral("appModel"), QVariant::fromValue(static_cast<QObject *>(&model))},
                                      {QStringLiteral("width"), size.width()},
                                      {QStringLiteral("height"), size.height()}});
        engine->load(QUrl(QStringLiteral("qrc:/DesktopMonitorTests/DeckTestWindow.qml")));
        if (engine->rootObjects().size() != 1) {
            return false;
        }
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
        return window;
    }

    ~Scene()
    {
        if (window) {
            window->close();
        }
        engine.reset();
    }
};

QQuickItem *deckItem(Scene &scene)
{
    auto *deck = item(scene.window, "desktopMonitorContent");
    return deck ? deck : item(scene.window, "deckTestContent");
}

bool waitCondition(const std::function<bool()> &condition, int timeout = 1500)
{
    QElapsedTimer elapsed; elapsed.start();
    do { QTest::qWait(16); if (condition()) return true; } while (elapsed.elapsed() < timeout);
    return false;
}

bool openDetails(Scene &scene, const QString &kind)
{
    const QByteArray buttonName = (kind + QStringLiteral("ViewAllButton")).toLatin1();
    auto *button = item(scene.window, buttonName.constData());
    auto *deck = deckItem(scene);
    if (!button || !deck) return false;
    button->forceActiveFocus(Qt::OtherFocusReason);
    QTest::keyClick(scene.window, Qt::Key_Return);
    return waitCondition([&] { return deck->property("detailsOpen").toBool()
        && deck->property("detailsKind").toString() == kind; }) && waitForDetailsLayout(scene.window);
}

QQuickItem *detailsItem(Scene &scene, const char *name)
{
    return item(item(scene.window, "detailsPane"), name);
}

QQuickItem *valueItem(QQuickItem *row)
{
    auto *value = item(row, "metricValue");
    return value ? value : row;
}

QList<QQuickItem *> namedRows(QQuickItem *parent, const QString &prefix)
{
    QList<QQuickItem *> rows;
    if (parent->objectName().startsWith(prefix)) rows.append(parent);
    for (auto *child : parent->childItems()) rows.append(namedRows(child, prefix));
    return rows;
}

SensorSnapshot sensorFixture(quint64 sequence, int count = SensorProbe::maximumReadings, qint64 cpuTemperature = 52000)
{
    SensorSnapshot snapshot; snapshot.sequence = sequence; snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
    for (int i = 0; i < count; ++i) {
        RawSensorReading reading;
        reading.itemKey = i == 0 ? QStringLiteral("fixture-cpu") : QStringLiteral("fixture-sensor-%1").arg(i, 4, 10, QLatin1Char('0'));
        reading.driver = i == 0 ? QStringLiteral("k10temp") : QStringLiteral("fixture-driver");
        reading.kind = i >= count - 2 ? QStringLiteral("fan") : QStringLiteral("temperature");
        reading.label = i == 0 ? QStringLiteral("Processor sensor") : QStringLiteral("Fixture sensor %1").arg(i);
        reading.source = QStringLiteral("Injected fixture source %1; no physical reading is implied").arg(i);
        reading.available = true;
        reading.rawValue = i == 0 ? cpuTemperature : reading.kind == QStringLiteral("fan") ? 2200 + i : 40000 + i;
        snapshot.readings.append(reading);
    }
    return snapshot;
}

GpuSnapshot gpuFixture(quint64 sequence, double first = 12.345)
{
    GpuSnapshot snapshot; snapshot.sequence = sequence; snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
    for (int i = 0; i < 4; ++i)
        snapshot.readings.append({i == 0 ? QStringLiteral("fixture-gpu") : QStringLiteral("fixture-gpu-%1").arg(i),
            QStringLiteral("Fixture graphics adapter %1").arg(i), true, i == 0 ? first : 20 + i, QStringLiteral("Injected fixture")});
    return snapshot;
}

DiskActivitySnapshot diskActivityFixture(quint64 sequence, bool available = true, double first = 23.78)
{
    DiskActivitySnapshot snapshot;
    snapshot.sequence = sequence; snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
    snapshot.sampleWindowMs = available ? 1000 : 0;
    snapshot.summary = available ? QStringLiteral("Injected whole-disk activity fixture")
                                 : QStringLiteral("Injected first baseline; activity needs a second sample");
    snapshot.readings = {{QStringLiteral("fixture-disk"), QStringLiteral("Example whole disk"), available, first,
                          QStringLiteral("Injected busy-time fixture; not storage capacity")},
                         {QStringLiteral("fixture-disk-2"), QStringLiteral("Second whole disk"), available, .4,
                          QStringLiteral("Injected second-disk fixture")}};
    return snapshot;
}

VpnSnapshot vpnFixture(quint64 sequence, int count = 16)
{
    VpnSnapshot snapshot; snapshot.sequence = sequence; snapshot.observedAtUtc = QDateTime::currentDateTimeUtc();
    snapshot.summary = QStringLiteral("Injected VPN inventory");
    for (int i = 0; i < count; ++i) {
        VpnReading reading;
        reading.itemKey = QStringLiteral("fixture-vpn-%1").arg(i, 3, 10, QLatin1Char('0'));
        reading.displayName = QStringLiteral("Fixture peer %1").arg(i);
        reading.addresses = QStringLiteral("192.0.2.%1").arg(i + 1);
        reading.provider = QStringLiteral("Tailscale"); reading.entryKind = QStringLiteral("peer");
        reading.connected = i % 2 == 0; reading.statusText = reading.connected ? QStringLiteral("Online") : QStringLiteral("Offline");
        reading.statusTone = reading.connected ? QStringLiteral("#39ff88") : QStringLiteral("#9bb5c8");
        reading.detail = QStringLiteral("Injected VPN fixture; not a real peer"); snapshot.readings.append(reading);
    }
    return snapshot;
}

bool refreshHologramFixtures(Scene &scene, quint64 sequence)
{
    auto *hardware = qobject_cast<HardwareModel *>(scene.model.hardwareModel());
    auto *activity = qobject_cast<DiskActivityModel *>(scene.model.diskActivityModel());
    auto *sensors = qobject_cast<SensorModel *>(scene.model.sensorModel());
    auto *gpu = qobject_cast<GpuModel *>(scene.model.gpuModel());
    auto *network = qobject_cast<NetworkModel *>(scene.model.networkModel());
    auto *workspace = qobject_cast<WorkspaceModel *>(scene.model.workspaceModel());
    if (!hardware || !activity || !sensors || !gpu || !network || !workspace) return false;
    SystemSnapshot system; system.sequence = sequence; system.collectedAtUtc = QDateTime::currentDateTimeUtc();
    system.cpu = {true, 18.5 + double(sequence), {}}; system.memory = {true, 50, {}};
    hardware->applySnapshot(system);
    activity->applySnapshot(diskActivityFixture(sequence, true, sequence == 2 ? 23.78 : 56.789));
    sensors->applySnapshot(sensorFixture(sequence, 32, 52000 + qint64(sequence) * 1000));
    gpu->applySnapshot(gpuFixture(sequence, double(sequence)));
    NetworkSnapshot sample; sample.sequence = sequence; sample.collectedAtUtc = QDateTime::currentDateTimeUtc();
    sample.summary = QStringLiteral("Injected hologram refresh fixture");
    sample.interfaces.append({QStringLiteral("workstation"), QStringLiteral("Example connection"),
        QStringLiteral("192.0.2.24"), QStringLiteral("Injected adapter detail"), 1, true});
    for (const auto &key : {QStringLiteral("local"), QStringLiteral("internet")}) {
        NetworkHealthReading reading; reading.itemKey = reading.displayName = key;
        reading.target = key == QStringLiteral("local") ? QStringLiteral("192.0.2.1") : QStringLiteral("198.51.100.1");
        reading.statusText = QStringLiteral("Reachable"); reading.statusTone = QStringLiteral("#39ff88");
        reading.latencyText = QStringLiteral("%1.0 ms").arg(sequence); reading.latencyTone = reading.statusTone;
        reading.lossText = QStringLiteral("0.0%"); reading.lossTone = reading.statusTone;
        reading.disconnectsText = QStringLiteral("0"); reading.lastSuccessText = QStringLiteral("Fixture check");
        reading.detail = QStringLiteral("Injected health fixture"); sample.health.append(reading);
    }
    network->applySnapshot(sample); network->vpnModel()->applySnapshot(vpnFixture(sequence));
    WorkspaceSnapshot session; session.sequence = sequence; session.collectedAtUtc = QDateTime::currentDateTimeUtc();
    session.userAvailable = session.deviceAvailable = session.uptimeAvailable = true;
    session.displayName = QStringLiteral("Fixture User <b>& Ω"); session.username = QStringLiteral("fixture-user");
    session.deviceName = QStringLiteral("fixture-device"); session.uptimeSeconds = 183845 + sequence;
    workspace->applySnapshot(session);
    workspace->updateClock(QDateTime::fromString(QStringLiteral("2025-01-01T00:00:01Z"), Qt::ISODate).addSecs(sequence));
    return true;
}

QString expectedPercent(double percentage)
{
    return QString::number(percentage, 'f', 2).rightJustified(6, QLatin1Char('0')) + QLatin1Char('%');
}

bool ready(Scene &scene)
{
    auto *flick = item(scene.window, "dashboardFlickable");
    if (!flick || flick->width() <= 0 || flick->height() <= 0) {
        return false;
    }
    for (const auto *name : panelNames) {
        auto *panel = item(scene.window, name);
        if (!panel || panel->width() <= 0 || panel->height() <= 0) {
            return false;
        }
    }
    return true;
}

bool stackedBehind(QQuickItem *decoration, QQuickItem *content)
{
    // Compare the first separate visual branches at their common ancestor.
    // This works for both a panel background and the unframed workspace.
    for (auto *backgroundBranch = decoration; backgroundBranch && backgroundBranch->parentItem();
         backgroundBranch = backgroundBranch->parentItem()) {
        auto *common = backgroundBranch->parentItem();
        auto *contentBranch = content;
        while (contentBranch && contentBranch->parentItem() != common)
            contentBranch = contentBranch->parentItem();
        if (!contentBranch) continue;
        if (contentBranch == backgroundBranch) return false;
        if (backgroundBranch->z() != contentBranch->z()) return backgroundBranch->z() < contentBranch->z();
        const auto children = common->childItems();
        return children.indexOf(backgroundBranch) < children.indexOf(contentBranch);
    }
    return false;
}
} // namespace

class LayoutTest final : public QObject
{
    Q_OBJECT

private:
    void checkHologramSurface(QQuickItem *panel, QQuickItem *surface, QQuickItem *content)
    {
        QVERIFY(panel && surface && content);
        QCOMPARE(item(panel, "hologramSurface"), surface);
        QCOMPARE(namedRows(panel, QStringLiteral("hologramSurface")).size(), 1);
        QCOMPARE(surface->property("treatment").toString(), QStringLiteral("hologram"));
        QVERIFY(surface->isVisible());
        QVERIFY(!surface->isEnabled());
        QVERIFY(surface->clip());
        const QQmlProperty ignored(surface, QStringLiteral("Accessible.ignored"), qmlContext(surface));
        QVERIFY2(ignored.isValid(), "Resolve the Accessible attached property in the surface's QML import context.");
        QVERIFY(ignored.read().toBool());
        QVERIFY(surface->width() > 0 && surface->height() > 0);
        const auto bounds = surface->mapRectToItem(panel, surface->boundingRect());
        QVERIFY(bounds.left() >= -tolerance && bounds.top() >= -tolerance);
        QVERIFY(bounds.right() <= panel->width() + tolerance && bounds.bottom() <= panel->height() + tolerance);
        QVERIFY2(stackedBehind(surface, content), "The hologram must remain behind panel content and controls.");
        for (auto *decoration : namedRows(surface, QString())) {
            QCOMPARE(decoration->acceptedMouseButtons(), Qt::MouseButtons(Qt::NoButton));
            QVERIFY(!decoration->acceptTouchEvents());
            QVERIFY(!decoration->acceptHoverEvents());
            QVERIFY(!decoration->filtersChildMouseEvents());
            QVERIFY(!decoration->hasActiveFocus() && !decoration->hasFocus());
            QVERIFY(!decoration->property("activeFocusOnTab").toBool());
        }
        for (auto *decoration : surface->findChildren<QObject *>()) {
            QVERIFY2(!decoration->inherits("QQuickPointerHandler") && !decoration->inherits("QQuickMouseArea"),
                     "A decorative surface must not install input handlers.");
            QVERIFY2(!decoration->inherits("QQuickAbstractAnimation") && !decoration->inherits("QQmlTimer"),
                     "The hologram treatment must not add animation or a refresh timer.");
        }
    }

    void checkGeometry(Scene &scene)
    {
        QString settlingFailure;
        QVERIFY2(waitForDeckLayout(scene.window, &settlingFailure), qPrintable(settlingFailure));
        auto *flick = item(scene.window, "dashboardFlickable");
        QVERIFY(flick);
        QVERIFY2(flick->height() >= 24, "The window leaves no readable vertical scrolling area.");
        QVERIFY(flick->property("clip").toBool());
        auto *content = qvariant_cast<QQuickItem *>(flick->property("contentItem"));
        QVERIFY(content);
        const qreal contentWidth = flick->property("contentWidth").toReal();
        const qreal contentHeight = flick->property("contentHeight").toReal();
        if (contentHeight > flick->height() + tolerance) {
            QVERIFY(flick->property("interactive").toBool());
        }
        QVERIFY(contentWidth <= flick->width() + tolerance);
        QVERIFY(std::abs(flick->property("contentX").toReal()) <= tolerance);

        QList<QRectF> rectangles;
        for (const auto *name : panelNames) {
            auto *panel = item(scene.window, name);
            QVERIFY2(panel, name);
            QVERIFY2(panel->isVisible(), name);
            const QRectF bounds = panel->mapRectToItem(content, QRectF(0, 0, panel->width(), panel->height()));
            QVERIFY2(bounds.left() >= -tolerance && bounds.right() <= flick->width() + tolerance, name);
            const QString extentDetail = QStringLiteral("%1: top=%2 bottom=%3 contentHeight=%4")
                .arg(QString::fromLatin1(name)).arg(bounds.top()).arg(bounds.bottom()).arg(contentHeight);
            QVERIFY2(bounds.top() >= -tolerance && bounds.bottom() <= contentHeight + tolerance,
                     qPrintable(extentDetail));
            for (const auto &other : rectangles) {
                const auto overlap = bounds.intersected(other);
                QVERIFY2(overlap.width() <= tolerance || overlap.height() <= tolerance,
                         "Responsive panels overlap one another.");
            }
            rectangles.append(bounds);
        }

        // The global checks above use one coherent snapshot. Scrolling pumps the
        // event loop, so recompute extents/bounds for each reachability check.
        for (const auto *name : panelNames) {
            auto *panel = item(scene.window, name);
            QVERIFY2(panel, name);
            const QRectF bounds = panel->mapRectToItem(content, QRectF(0, 0, panel->width(), panel->height()));
            qreal maximum = std::max<qreal>(0, flick->property("contentHeight").toReal() - flick->height());
            QVERIFY(flick->setProperty("contentY", std::clamp(bounds.top(), qreal(0), maximum)));
            QCoreApplication::processEvents();
            const QRectF top = panel->mapRectToItem(flick, QRectF(0, 0, panel->width(), panel->height()));
            QVERIFY2(top.top() >= -tolerance && top.top() < flick->height(), name);
            const QRectF currentBounds = panel->mapRectToItem(content, QRectF(0, 0, panel->width(), panel->height()));
            maximum = std::max<qreal>(0, flick->property("contentHeight").toReal() - flick->height());
            QVERIFY(flick->setProperty("contentY", std::clamp(currentBounds.bottom() - flick->height(), qreal(0), maximum)));
            QCoreApplication::processEvents();
            const QRectF bottom = panel->mapRectToItem(flick, QRectF(0, 0, panel->width(), panel->height()));
            QVERIFY2(bottom.bottom() <= flick->height() + tolerance && bottom.bottom() > 0, name);
        }

        auto *hardware = item(scene.window, "hardwarePanel");
        QVERIFY(hardware);
        qreal labelLeft = 0;
        qreal valueRight = 0;
        bool first = true;
        for (const auto *name : hardwareRows) {
            auto *row = item(hardware, name);
            QVERIFY2(row, name);
            auto *label = item(row, "metricLabel");
            if (!label) {
                const auto expectedLabel = row->property("label").toString();
                for (auto *candidate : namedRows(row, QString()))
                    if (candidate->property("text").isValid() && candidate->property("text").toString() == expectedLabel) { label = candidate; break; }
            }
            auto *value = item(row, "metricValue");
            QVERIFY(label);
            QVERIFY(value);
            const auto labelBounds = label->mapRectToItem(hardware, QRectF(0, 0, label->width(), label->height()));
            const auto valueBounds = value->mapRectToItem(hardware, QRectF(0, 0, value->width(), value->height()));
            if (first) {
                labelLeft = labelBounds.left();
                valueRight = valueBounds.right();
                first = false;
            }
            QVERIFY2(std::abs(labelBounds.left() - labelLeft) <= tolerance, name);
            QVERIFY2(std::abs(valueBounds.right() - valueRight) <= tolerance, name);
            QVERIFY2(valueBounds.right() <= hardware->width() + tolerance, name);
            const qreal verticalOverlap = std::min(labelBounds.bottom(), valueBounds.bottom())
                - std::max(labelBounds.top(), valueBounds.top());
            if (verticalOverlap > tolerance) {
                QVERIFY2(labelBounds.right() <= valueBounds.left() + tolerance, name);
            } else {
                QVERIFY2(labelBounds.bottom() <= valueBounds.top() + tolerance,
                         "Stacked metric labels must precede their values.");
            }
            if (verticalOverlap > tolerance && label->property("lineCount").toInt() == 1
                && value->property("lineCount").toInt() == 1) {
                const auto labelBaseline = labelBounds.top() + label->baselineOffset();
                const auto valueBaseline = valueBounds.top() + value->baselineOffset();
                QVERIFY2(std::abs(labelBaseline - valueBaseline) <= tolerance, name);
            }
        }
        QList<QQuickItem *> values;
        visualValues(qvariant_cast<QQuickItem *>(item(scene.window, "dashboardFlickable")->property("contentItem")), values);
        QVERIFY(values.size() >= static_cast<int>(hardwareRows.size()));
        for (auto *value : values) {
            QVERIFY(!value->property("text").toString().isEmpty());
            QVERIFY2(!value->property("truncated").toBool(), qPrintable(value->property("text").toString()));
            QVERIFY(value->property("paintedWidth").toReal() <= value->width() + tolerance);
            QVERIFY(value->property("paintedHeight").toReal() <= value->height() + tolerance);
            const auto bounds = value->mapRectToItem(content, QRectF(0, 0, value->width(), value->height()));
            QVERIFY(bounds.left() >= -tolerance && bounds.right() <= flick->width() + tolerance);
        }
        QVERIFY2(scene.warnings.isEmpty(), "The real QML layout emitted warnings.");
    }

private slots:
    void init()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral(".*")));
    }

    void bundledTelemetryFontLoadsAndKeepsNumericColumnsMonospaced()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(1280, 800)));
        QTRY_VERIFY_WITH_TIMEOUT(ready(scene), 1500);
        QTRY_VERIFY_WITH_TIMEOUT(scene.window->property("fontResourceReady").toBool(), 1500);
        const QString family = QStringLiteral("JetBrains Mono");
        QCOMPARE(scene.window->property("telemetryFontFamily").toString(), family);

        QList<QQuickItem *> values;
        visualValues(qvariant_cast<QQuickItem *>(item(scene.window, "dashboardFlickable")->property("contentItem")), values);
        QVERIFY2(values.size() >= static_cast<int>(hardwareRows.size()),
                 "Verify the fonts used by the actual numeric metric delegates.");
        for (auto *value : values) {
            const QFont requested = qvariant_cast<QFont>(value->property("font"));
            // Qt may qualify QFontInfo's display family with a foundry when
            // the same family is installed system-wide. Verify the request
            // here and the actual raw font/glyph metrics below.
            QCOMPARE(requested.families(), QStringList{family});
            const QRawFont actual = QRawFont::fromFont(requested);
            QVERIFY(actual.isValid());
            QCOMPARE(actual.familyName(), family);
            const auto glyphs = actual.glyphIndexesForString(QStringLiteral("0123456789%/.:"));
            QVERIFY(!glyphs.isEmpty());
            for (const auto glyph : glyphs) QVERIFY(glyph != 0);
            const auto advances = actual.advancesForGlyphIndexes(glyphs);
            QCOMPARE(advances.size(), glyphs.size());
            QVERIFY(advances.first().x() > 0);
            for (const auto &advance : advances) {
                QVERIFY2(std::abs(advance.x() - advances.first().x()) < 0.01,
                         "Numeric metrics must keep fixed-width glyph advances after font loading.");
            }
        }
        checkGeometry(scene);
        QVERIFY(scene.warnings.isEmpty());
    }

    void embeddedWallpaperLoadsAndCropsWithoutUserConfiguration()
    {
        const QUrl source(QStringLiteral("qrc:/DesktopMonitor/images/CyberpunkNeon.png"));
        const QImage pixels(QStringLiteral(":/DesktopMonitor/images/CyberpunkNeon.png"));
        QVERIFY2(!pixels.isNull(), "The shipped PNG must decode from the application resource without host files.");
        QVERIFY(pixels.width() > 0 && pixels.height() > 0);
        Scene scene; QVERIFY(scene.load(QSize(1920, 1036)));
        QPointer<QQuickItem> wallpaper = item(scene.window, "desktopWallpaper"); QVERIFY(wallpaper);
        const auto *meta = wallpaper->metaObject();
        const int statusIndex = meta->indexOfEnumerator("Status");
        const int fillModeIndex = meta->indexOfEnumerator("FillMode");
        QVERIFY(statusIndex >= 0 && fillModeIndex >= 0);
        const int readyStatus = meta->enumerator(statusIndex).keyToValue("Ready");
        const int cropMode = meta->enumerator(fillModeIndex).keyToValue("PreserveAspectCrop");
        QVERIFY(readyStatus >= 0 && cropMode >= 0);
        for (const QSize size : {QSize(1920, 1036), QSize(390, 844), QSize(1280, 800)}) {
            scene.window->resize(size); checkGeometry(scene);
            QTRY_COMPARE_WITH_TIMEOUT(wallpaper->property("status").toInt(), readyStatus, 1500);
            QCOMPARE(wallpaper->property("source").toUrl(), source);
            QVERIFY(!wallpaper->property("source").toUrl().isLocalFile());
            QCOMPARE(wallpaper->property("fillMode").toInt(), cropMode);
            QVERIFY(wallpaper->isVisible());
            auto *deck = deckItem(scene); QVERIFY(deck);
            const QRectF bounds = wallpaper->mapRectToItem(deck, QRectF(0, 0, wallpaper->width(), wallpaper->height()));
            QVERIFY(std::abs(bounds.left()) <= tolerance && std::abs(bounds.top()) <= tolerance);
            QVERIFY(std::abs(bounds.width() - deck->width()) <= tolerance);
            QVERIFY(std::abs(bounds.height() - deck->height()) <= tolerance);
            const qreal scale = std::max(wallpaper->width() / pixels.width(), wallpaper->height() / pixels.height());
            const qreal paintedWidth = wallpaper->property("paintedWidth").toReal();
            const qreal paintedHeight = wallpaper->property("paintedHeight").toReal();
            QVERIFY(std::abs(paintedWidth - pixels.width() * scale) <= tolerance);
            QVERIFY(std::abs(paintedHeight - pixels.height() * scale) <= tolerance);
            QVERIFY(paintedWidth + tolerance >= wallpaper->width());
            QVERIFY(paintedHeight + tolerance >= wallpaper->height());
            QVERIFY(scene.warnings.isEmpty());
        }
    }

    void allOverviewHologramsStayBehindControlsAndRetainIdentityAcrossRefreshes()
    {
        Scene scene; QVERIFY(scene.load(QSize(1920, 1036))); QVERIFY(refreshHologramFixtures(scene, 2));
        QVERIFY(waitForDeckLayout(scene.window));
        const std::array<const char *, 4> controls = {
            "uplinkViewAllButton", "workspaceViewAllButton", "hardwareViewAllButton", "healthViewAllButton"};
        QList<QPointer<QQuickItem>> panels, surfaces;
        QByteArray sharedClass;
        for (const auto *name : panelNames) {
            auto *panel = item(scene.window, name); QVERIFY2(panel, name); panels.append(panel);
            auto *surface = item(panel, "hologramSurface"); QVERIFY2(surface, name); surfaces.append(surface);
            if (sharedClass.isEmpty()) sharedClass = surface->metaObject()->className();
            QCOMPARE(QByteArray(surface->metaObject()->className()), sharedClass);
        }
        QPointer<QQuickItem> cpu = item(scene.window, "previewHardware_cpu");
        QPointer<QQuickItem> disk = item(scene.window, "previewDiskActivity");
        QPointer<QQuickItem> gpu = item(scene.window, "previewGpu_fixture-gpu");
        QPointer<QQuickItem> sensor = item(scene.window, "previewSensor_fixture-cpu");
        QPointer<QQuickItem> peer = item(scene.window, "previewVpn_fixture-vpn-000");
        QVERIFY(cpu && disk && gpu && sensor && peer);
        QCOMPARE(valueItem(disk)->property("text").toString(), QStringLiteral("023.78%"));
        quint64 sequence = 2;
        for (const auto size : {QSize(1920, 1036), QSize(840, 700), QSize(360, 640), QSize(320, 220)}) {
            scene.window->resize(size); QVERIFY(waitForDeckLayout(scene.window));
            for (int i = 0; i < int(panelNames.size()); ++i) {
                QCOMPARE(item(scene.window, panelNames[i]), panels[i].data());
                QCOMPARE(item(panels[i], "hologramSurface"), surfaces[i].data());
                QCOMPARE(surfaces[i]->parentItem(), panels[i].data());
                checkHologramSurface(panels[i], surfaces[i], item(panels[i], controls[i]));
                const qreal originalBase = .48;
                QVERIFY(std::abs(surfaces[i]->property("baseOpacity").toReal() - originalBase) < .000001);
            }
            QVERIFY(refreshHologramFixtures(scene, ++sequence));
            QTRY_COMPARE_WITH_TIMEOUT(valueItem(disk)->property("text").toString(), QStringLiteral("056.79%"), 1500);
            QVERIFY(waitForDeckLayout(scene.window));
            QCOMPARE(item(scene.window, "previewHardware_cpu"), cpu.data());
            QCOMPARE(item(scene.window, "previewDiskActivity"), disk.data());
            QCOMPARE(item(scene.window, "previewGpu_fixture-gpu"), gpu.data());
            QCOMPARE(item(scene.window, "previewSensor_fixture-cpu"), sensor.data());
            QCOMPARE(item(scene.window, "previewVpn_fixture-vpn-000"), peer.data());
            for (int i = 0; i < int(panelNames.size()); ++i)
                QCOMPARE(item(panels[i], "hologramSurface"), surfaces[i].data());
        }
        QVERIFY(scene.warnings.isEmpty());
    }

    void workspaceHeaderKeepsBrandAndAutomaticWelcomeInsideOneTrapezoid_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<qreal>("scale");
        QTest::newRow("wide") << QSize(1920, 1036) << qreal(1);
        QTest::newRow("three-columns") << QSize(1280, 800) << qreal(1);
        QTest::newRow("two-columns") << QSize(840, 700) << qreal(1);
        QTest::newRow("narrow-scaled") << QSize(360, 640) << qreal(1.4);
        QTest::newRow("minimum-scaled") << QSize(320, 220) << qreal(1.4);
    }

    void workspaceHeaderKeepsBrandAndAutomaticWelcomeInsideOneTrapezoid()
    {
        QFETCH(QSize, size);
        QFETCH(qreal, scale);
        Scene scene; QVERIFY(scene.load(size));
        QVERIFY(scene.window->setProperty("fontScale", scale));
        QVERIFY(waitForDeckLayout(scene.window));
        QPointer<QQuickItem> panel = item(scene.window, "workspacePanel");
        QPointer<QQuickItem> brand = item(panel, "appTitleLabel");
        QPointer<QQuickItem> greeting = item(panel, "workspaceUser");
        QPointer<QQuickItem> button = item(panel, "workspaceViewAllButton");
        auto *surface = item(panel, "hologramSurface");
        auto *frame = item(panel, "workspaceTrapezoidFrame");
        auto *workspace = qobject_cast<WorkspaceModel *>(scene.model.workspaceModel());
        QVERIFY(panel && brand && greeting && button && surface && frame && workspace);
        QCOMPARE(panel->property("headerShape").toString(), QStringLiteral("inverted-trapezoid"));
        const qreal inset = surface->property("resolvedTrapezoidInset").toReal();
        QVERIFY(inset > 0 && inset < panel->width() / 3);
        QVERIFY(panel->width() - 2 * inset > panel->width() / 3);
        QCOMPARE(frame->property("lowerInset").toReal(), inset);
        QCOMPARE(brand->property("text").toString(), QStringLiteral("KHALIBUR TECHNOLOGIES"));
        QVERIFY(greeting->property("text").toString().contains(workspace->displayName()));
        int brands = 0;
        for (auto *candidate : namedRows(deckItem(scene), QString()))
            if (candidate->property("text").toString() == QStringLiteral("KHALIBUR TECHNOLOGIES")) ++brands;
        QCOMPARE(brands, 1);
        for (const auto *name : {"appTitleLabel", "workspaceUser", "workspaceDevice", "workspaceViewAllButton"}) {
            auto *child = item(panel, name); QVERIFY(child);
            const auto bounds = child->mapRectToItem(panel, child->boundingRect());
            QVERIFY2(bounds.left() >= inset + 8 && bounds.right() <= panel->width() - inset - 8, name);
            QVERIFY2(bounds.top() >= 8 && bounds.bottom() <= panel->height() - 8, name);
            if (child->property("textFormat").isValid()) {
                QCOMPARE(child->property("textFormat").toInt(), int(Qt::PlainText));
                QVERIFY(child->property("paintedWidth").toReal() <= child->width() + tolerance);
                QVERIFY(child->property("paintedHeight").toReal() <= child->height() + tolerance);
            }
        }
        QVERIFY(!frame->isEnabled());
        const QQmlProperty ignored(frame, QStringLiteral("Accessible.ignored"), qmlContext(frame));
        QVERIFY(ignored.isValid() && ignored.read().toBool());
        checkHologramSurface(panel, surface, button);

        WorkspaceSnapshot changed;
        changed.sequence = 2; changed.collectedAtUtc = QDateTime::currentDateTimeUtc();
        changed.userAvailable = changed.deviceAvailable = changed.uptimeAvailable = true;
        changed.displayName = QStringLiteral("Another Linux User with an intentionally long display name <b>& Ω");
        changed.username = QStringLiteral("another-user"); changed.deviceName = QStringLiteral("another-device");
        changed.uptimeSeconds = 123;
        workspace->applySnapshot(changed);
        QTRY_VERIFY_WITH_TIMEOUT(greeting->property("text").toString().contains(changed.displayName), 1500);
        QVERIFY(waitForDeckLayout(scene.window));
        QVERIFY(greeting->property("paintedWidth").toReal() <= greeting->width() + tolerance);
        QVERIFY(greeting->property("paintedHeight").toReal() <= greeting->height() + tolerance);
        const auto greetingBounds = greeting->mapRectToItem(panel, greeting->boundingRect());
        QVERIFY(greetingBounds.left() >= inset + 8 && greetingBounds.right() <= panel->width() - inset - 8);
        QVERIFY(greetingBounds.bottom() <= panel->height() - 8);
        QCOMPARE(item(scene.window, "workspacePanel"), panel.data());
        QCOMPARE(item(panel, "appTitleLabel"), brand.data());
        QCOMPARE(item(panel, "workspaceUser"), greeting.data());
        QCOMPARE(item(panel, "workspaceViewAllButton"), button.data());
        button->forceActiveFocus(Qt::OtherFocusReason);
        QTest::keyClick(scene.window, Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(deckItem(scene)->property("detailsKind").toString(), QStringLiteral("workspace"), 1500);
        QVERIFY(waitForDetailsLayout(scene.window));
        QVERIFY(scene.warnings.isEmpty());
    }

    void sharedHologramTextureClipsItsTaperWithoutChangingTheDefaultShape()
    {
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/DesktopMonitor/HologramSurface.qml")));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QQuickWindow window;
        const QColor background(QStringLiteral("#102030"));
        window.setColor(background); window.resize(240, 120);
        std::unique_ptr<QObject> object(component.createWithInitialProperties({
            {QStringLiteral("width"), 240.0}, {QStringLiteral("height"), 120.0},
            {QStringLiteral("cornerCut"), 0.0}, {QStringLiteral("trapezoidInset"), 40.0},
            {QStringLiteral("baseColor"), QColor(Qt::red)}, {QStringLiteral("baseOpacity"), 1.0},
            {QStringLiteral("textureStrength"), 0.0}}));
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *surface = qobject_cast<QQuickItem *>(object.get()); QVERIFY(surface);
        surface->setParentItem(window.contentItem()); window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window, 1500));
        QImage image;
        const auto waitForPixel = [&](int x, int y, const QColor &expected) {
            QElapsedTimer deadline; deadline.start();
            do {
                window.requestUpdate(); QTest::qWait(16); image = window.grabWindow();
                if (!image.isNull() && image.pixelColor(x, y) == expected) return true;
            } while (deadline.elapsed() < 1500);
            return false;
        };
        QVERIFY(waitForPixel(120, 60, QColor(Qt::red)));
        QCOMPARE(image.pixelColor(20, 15), QColor(Qt::red));
        QCOMPARE(image.pixelColor(20, 100), background);
        QCOMPARE(image.pixelColor(220, 100), background);
        QCOMPARE(image.pixelColor(120, 100), QColor(Qt::red));
        QVERIFY(surface->setProperty("trapezoidInset", 0.0));
        QVERIFY(waitForPixel(20, 100, QColor(Qt::red)));
        QCOMPARE(image.pixelColor(220, 100), QColor(Qt::red));
        QVERIFY(surface->setProperty("trapezoidInset", 1000.0));
        QCOMPARE(surface->property("resolvedTrapezoidInset").toReal(), qreal(80));
        QVERIFY(warnings.isEmpty());
        window.close();
    }

    void allViewAllHologramsStayDecorativeAndPreserveOpenContent_data()
    {
        QTest::addColumn<QString>("kind"); QTest::addColumn<QByteArray>("rowName");
        QTest::newRow("hardware") << QStringLiteral("hardware") << QByteArray("sensor_fixture-cpu");
        QTest::newRow("uplink") << QStringLiteral("uplink") << QByteArray("vpnDevice_fixture-vpn-000");
        QTest::newRow("workspace") << QStringLiteral("workspace") << QByteArray("workspaceDevice");
        QTest::newRow("health") << QStringLiteral("health") << QByteArray("health_local");
    }

    void allViewAllHologramsStayDecorativeAndPreserveOpenContent()
    {
        QFETCH(QString, kind); QFETCH(QByteArray, rowName);
        Scene scene; QVERIFY(scene.load(QSize(840, 700))); QVERIFY(refreshHologramFixtures(scene, 2));
        QVERIFY(openDetails(scene, kind));
        QPointer<QQuickItem> pane = item(scene.window, "detailsPane");
        QPointer<QQuickItem> panel = detailsItem(scene, "detailsPanelSurface");
        QPointer<QQuickItem> surface = item(panel, "hologramSurface");
        QPointer<QQuickItem> close = detailsItem(scene, "detailsCloseButton");
        QPointer<QQuickItem> loader = detailsItem(scene, "detailsContentLoader");
        QPointer<QQuickItem> flick = detailsItem(scene, "detailsFlickable");
        QPointer<QQuickItem> row = detailsItem(scene, rowName.constData());
        QVERIFY(pane && panel && surface && close && loader && flick && row);
        QPointer<QObject> loaded = qvariant_cast<QObject *>(loader->property("item")); QVERIFY(loaded);
        auto *overviewSurface = item(item(scene.window, "uplinkPanel"), "hologramSurface"); QVERIFY(overviewSurface);
        QCOMPARE(QByteArray(surface->metaObject()->className()), QByteArray(overviewSurface->metaObject()->className()));
        QCOMPARE(surface->parentItem(), panel.data());
        checkHologramSurface(panel, surface, close);
        QVERIFY(stackedBehind(surface, loader));
        QVERIFY(std::abs(surface->property("baseOpacity").toReal() - 251.0 / 255.0) < .000001);
        const qreal offset = std::floor(std::min(qreal(80), std::max(qreal(0),
            flick->property("contentHeight").toReal() - flick->height()) / 2));
        QVERIFY(flick->setProperty("contentY", offset)); flick->forceActiveFocus(Qt::OtherFocusReason);
        QPointer<QQuickItem> focus = scene.window->activeFocusItem(); QVERIFY(focus);
        const auto bounds = surface->mapRectToItem(panel, surface->boundingRect());
        QVERIFY(refreshHologramFixtures(scene, 3)); QVERIFY(waitForDetailsLayout(scene.window));
        QCOMPARE(item(scene.window, "detailsPane"), pane.data());
        QCOMPARE(detailsItem(scene, "detailsPanelSurface"), panel.data());
        QCOMPARE(item(panel, "hologramSurface"), surface.data());
        QCOMPARE(qvariant_cast<QObject *>(loader->property("item")), loaded.data());
        QCOMPARE(detailsItem(scene, rowName.constData()), row.data());
        QCOMPARE(flick->property("contentY").toReal(), offset);
        QCOMPARE(scene.window->activeFocusItem(), focus.data());
        QCOMPARE(surface->mapRectToItem(panel, surface->boundingRect()), bounds);
        QVERIFY(deckItem(scene)->property("detailsOpen").toBool());
        QCOMPARE(deckItem(scene)->property("detailsKind").toString(), kind);
        checkHologramSurface(panel, surface, close);
        // The new decoration must not intercept a real pointer click on CLOSE.
        QTest::mouseClick(scene.window, Qt::LeftButton, Qt::NoModifier,
            close->mapToScene(QPointF(close->width() / 2, close->height() / 2)).toPoint());
        QTRY_VERIFY_WITH_TIMEOUT(!deckItem(scene)->property("detailsOpen").toBool(), 1500);
        QVERIFY(item(scene.window, "dashboardFlickable")->isEnabled());
        QVERIFY(scene.warnings.isEmpty());
    }

    void layoutSettlingRejectsPersistentPanelOverflow()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(1280, 800)));
        QString detail;
        QVERIFY2(waitForDeckLayout(scene.window, &detail), qPrintable(detail));
        auto *panel = item(scene.window, "uplinkPanel");
        QVERIFY(panel);
        // Deliberately corrupt only the fixture geometry; waiting must not
        // accept stable clipping or overwrite this failure with a new binding.
        QVERIFY(QQmlProperty(panel, QStringLiteral("x")).write(-32));
        QVERIFY(!waitForDeckLayout(scene.window, &detail, 120));
        QVERIFY2(detail.contains(QStringLiteral("outside")), qPrintable(detail));
        QVERIFY2(detail.contains(QStringLiteral("uplinkPanel")), qPrintable(detail));
        QVERIFY(scene.warnings.isEmpty());
    }

    void responsivePanels_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<int>("columns");
        QTest::newRow("wide") << QSize(1280, 800) << 3;
        QTest::newRow("full-hd") << QSize(1920, 1036) << 3;
        QTest::newRow("two-columns") << QSize(840, 700) << 2;
        QTest::newRow("compact") << QSize(800, 600) << 1;
        QTest::newRow("phone-like") << QSize(360, 640) << 1;
        QTest::newRow("minimum") << QSize(320, 220) << 1;
        QTest::newRow("short") << QSize(1280, 400) << 3;
    }

    void responsivePanels()
    {
        QFETCH(QSize, size);
        QFETCH(int, columns);
        Scene scene;
        QVERIFY(scene.load(size));
        QTRY_VERIFY_WITH_TIMEOUT(scene.window->isVisible() && ready(scene), 1500);
        QTRY_COMPARE_WITH_TIMEOUT(scene.window->size(), size, 1500);
        QTest::qWait(30);
        QCOMPARE(scene.window->property("panelColumns").toInt(), columns);
        checkGeometry(scene);
    }

    void resizeAndFontScaleRetainPanelsAndModelBindings()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(1920, 1036)));
        QTRY_VERIFY_WITH_TIMEOUT(ready(scene), 1500);
        QTest::qWait(30);
        QList<QPointer<QQuickItem>> original;
        for (const auto *name : panelNames) {
            original.append(item(scene.window, name));
        }
        QPointer<QQuickItem> usage = item(scene.window, "previewHardware_cpu");
        QPointer<QQuickItem> device = item(scene.window, "previewGpu_fixture-gpu");
        QVERIFY(usage && device);
        auto *value = item(usage, "metricValue");
        QVERIFY(value);
        const int originalPixels = value->property("font").value<QFont>().pixelSize();
        const auto title = QStringLiteral("Desktop Monitor v2 — a longer development preview title used to verify wrapping and live model bindings");
        scene.model.setAppTitle(title);
        QVERIFY(scene.window->setProperty("fontScale", 1.4));
        for (const auto &size : {QSize(800, 600), QSize(360, 640), QSize(320, 220), QSize(1920, 1036)}) {
            scene.window->resize(size);
            QTRY_COMPARE_WITH_TIMEOUT(scene.window->size(), size, 1500);
            QTest::qWait(30);
            checkGeometry(scene);
            for (std::size_t index = 0; index < panelNames.size(); ++index) {
                QVERIFY(original.at(static_cast<int>(index)));
                QCOMPARE(item(scene.window, panelNames[index]), original.at(static_cast<int>(index)).data());
            }
            QCOMPARE(item(scene.window, "previewHardware_cpu"), usage.data());
            QCOMPARE(item(scene.window, "previewGpu_fixture-gpu"), device.data());
            QCOMPARE(scene.window->title(), title);
            auto *titleLabel = item(scene.window, "appTitleLabel");
            QVERIFY(titleLabel);
            QCOMPARE(titleLabel->property("text").toString(), QStringLiteral("KHALIBUR TECHNOLOGIES"));
        }
        QVERIFY(value->property("font").value<QFont>().pixelSize() > originalPixels);
        scene.window->setProperty("fontScale", 1.0);
        scene.model.setAppTitle(QStringLiteral("Desktop Monitor v2 | resized back"));
        QTRY_COMPARE_WITH_TIMEOUT(value->property("font").value<QFont>().pixelSize(), originalPixels, 1500);
        QCOMPARE(scene.window->property("panelColumns").toInt(), 3);
        QVERIFY(scene.warnings.isEmpty());
    }

    void viewAllKeyboardScrollingKeepsFirstAndLastContentReachable()
    {
        Scene scene; QVERIFY(scene.load(QSize(320, 220)));
        qobject_cast<SensorModel *>(scene.model.sensorModel())->applySnapshot(sensorFixture(2));
        QString settled;
        QVERIFY2(waitForDeckLayout(scene.window, &settled), qPrintable(settled));
        auto *overview = item(scene.window, "dashboardFlickable");
        QVERIFY(overview);
        const qreal overviewMaximum = overview->property("contentHeight").toReal() - overview->height();
        QVERIFY(overviewMaximum > overview->height());
        overview->forceActiveFocus(Qt::OtherFocusReason);
        QTest::keyClick(scene.window, Qt::Key_End);
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(overview->property("contentY").toReal() - overviewMaximum) <= tolerance, 1500);
        QTest::keyClick(scene.window, Qt::Key_Home);
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(overview->property("contentY").toReal()) <= tolerance, 1500);
        QVERIFY(openDetails(scene, QStringLiteral("hardware")));
        auto *flick = detailsItem(scene, "detailsFlickable");
        QVERIFY(flick);
        const qreal maximum = flick->property("contentHeight").toReal() - flick->height();
        QVERIFY(maximum > flick->height());
        flick->forceActiveFocus(Qt::OtherFocusReason);
        QVERIFY(flick->setProperty("contentY", 0.0));
        QTest::keyClick(scene.window, Qt::Key_Down);
        QTRY_VERIFY_WITH_TIMEOUT(flick->property("contentY").toReal() > 0, 1500);
        const qreal first = flick->property("contentY").toReal();
        QTest::keyClick(scene.window, Qt::Key_PageDown);
        QTRY_VERIFY_WITH_TIMEOUT(flick->property("contentY").toReal() > first, 1500);
        QTest::keyClick(scene.window, Qt::Key_End);
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(flick->property("contentY").toReal() - maximum) <= tolerance, 1500);
        QTest::keyClick(scene.window, Qt::Key_Down);
        QVERIFY(std::abs(flick->property("contentY").toReal() - maximum) <= tolerance);
        QTest::keyClick(scene.window, Qt::Key_PageUp);
        QTRY_VERIFY_WITH_TIMEOUT(flick->property("contentY").toReal() < maximum, 1500);
        QTest::keyClick(scene.window, Qt::Key_Home);
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(flick->property("contentY").toReal()) <= tolerance, 1500);
        QTest::keyClick(scene.window, Qt::Key_Up);
        QVERIFY(std::abs(flick->property("contentY").toReal()) <= tolerance);
        QVERIFY(scene.warnings.isEmpty());
    }

    void compactDesktopFitsWorkAreaAndLeavesTheCenterOpen()
    {
        Scene scene; QVERIFY(scene.load(QSize(1920, 1036)));
        qobject_cast<SensorModel *>(scene.model.sensorModel())->applySnapshot(sensorFixture(2));
        qobject_cast<GpuModel *>(scene.model.gpuModel())->applySnapshot(gpuFixture(2));
        qobject_cast<NetworkModel *>(scene.model.networkModel())->vpnModel()->applySnapshot(vpnFixture(1));
        checkGeometry(scene);
        auto *flick = item(scene.window, "dashboardFlickable");
        QVERIFY(flick);
        QVERIFY(flick->property("contentHeight").toReal() <= flick->height() + tolerance);
        QCOMPARE(flick->property("contentY").toReal(), qreal(0));
        auto *space = item(scene.window, "desktopOpenSpace");
        QVERIFY(space && space->isVisible());
        QVERIFY(space->width() >= 500 && space->height() >= 300);
        const auto empty = space->mapRectToItem(scene.window->contentItem(), QRectF(0, 0, space->width(), space->height()));
        for (const auto *name : panelNames) {
            auto *panel = item(scene.window, name);
            const auto bounds = panel->mapRectToItem(scene.window->contentItem(), QRectF(0, 0, panel->width(), panel->height()));
            const auto overlap = bounds.intersected(empty);
            QVERIFY2(overlap.width() <= tolerance || overlap.height() <= tolerance, name);
        }
        auto *hardware = item(scene.window, "hardwarePanel");
        auto *uplink = item(scene.window, "uplinkPanel");
        auto *workspace = item(scene.window, "workspacePanel");
        auto *health = item(scene.window, "connectionHealthPanel");
        const auto panelBounds = [flick](QQuickItem *panel) {
            return panel->mapRectToItem(flick, QRectF(0, 0, panel->width(), panel->height()));
        };
        const auto left = panelBounds(uplink), right = panelBounds(hardware);
        const auto top = panelBounds(workspace), bottom = panelBounds(health);
        QVERIFY(std::abs(left.left()) <= tolerance);
        QVERIFY(std::abs(right.right() - flick->width()) <= tolerance);
        QVERIFY(left.right() <= top.left() + tolerance && top.right() <= right.left() + tolerance);
        QVERIFY(std::abs(top.center().x() - bottom.center().x()) <= tolerance);
        QVERIFY(std::abs(bottom.bottom() - flick->height()) <= tolerance);
        QCOMPARE(namedRows(hardware, QStringLiteral("previewHardware_")).size(), 2);
        QCOMPARE(namedRows(hardware, QStringLiteral("previewStorage_")).size(), 0);
        QCOMPARE(namedRows(hardware, QStringLiteral("previewDiskActivity")).size(), 1);
        QCOMPARE(namedRows(hardware, QStringLiteral("previewGpu_")).size(), 2);
        QCOMPARE(namedRows(hardware, QStringLiteral("previewSensor_")).size(), 5);
        QCOMPARE(namedRows(uplink, QStringLiteral("previewVpn_")).size(), 6);
        QVERIFY(!item(scene.window, "sensor_fixture-cpu"));
        QVERIFY(!item(scene.window, "gpu_fixture-gpu"));
        QVERIFY(!item(scene.window, "storageDetail_home"));
        QVERIFY(!deckItem(scene)->property("detailsOpen").toBool());
        QVERIFY(!item(scene.window, "demoNotice"));
        QVERIFY(scene.warnings.isEmpty());
    }

    void hardwareViewAllPreservesScrollFocusAndRowsAcrossRefreshes()
    {
        Scene scene; QVERIFY(scene.load(QSize(840, 700)));
        auto *sensors = qobject_cast<SensorModel *>(scene.model.sensorModel());
        auto *gpu = qobject_cast<GpuModel *>(scene.model.gpuModel());
        sensors->applySnapshot(sensorFixture(2)); gpu->applySnapshot(gpuFixture(2));
        const int windowsBefore = QGuiApplication::allWindows().size();
        QVERIFY(openDetails(scene, QStringLiteral("hardware")));
        QCOMPARE(QGuiApplication::allWindows().size(), windowsBefore);
        auto *flick = detailsItem(scene, "detailsFlickable");
        auto *pane = item(scene.window, "detailsPane");
        QVERIFY(flick && pane);
        QVERIFY(flick->property("contentHeight").toReal() > flick->height() * 2);
        QPointer<QQuickItem> row = detailsItem(scene, "sensor_fixture-cpu");
        QPointer<QQuickItem> adapter = detailsItem(scene, "gpu_fixture-gpu");
        QVERIFY(row && adapter);
        auto *temperature = item(row, "metricValue");
        auto *percentage = item(adapter, "metricValue");
        QVERIFY(temperature && percentage);
        flick->forceActiveFocus(Qt::OtherFocusReason);
        const qreal offset = std::floor(std::min(qreal(1200), (flick->property("contentHeight").toReal() - flick->height()) / 2));
        QVERIFY(offset > 0); QVERIFY(flick->setProperty("contentY", offset));
        QPointer<QQuickItem> focus = scene.window->activeFocusItem();
        QVERIFY(focus);
        for (quint64 sequence = 3; sequence < 8; ++sequence) {
            sensors->applySnapshot(sensorFixture(sequence, SensorProbe::maximumReadings, 52000 + qint64(sequence) * 1000));
            gpu->applySnapshot(gpuFixture(sequence, double(sequence)));
            QTRY_COMPARE_WITH_TIMEOUT(percentage->property("text").toString(), expectedPercent(double(sequence)), 1500);
            QVERIFY(waitForDetailsLayout(scene.window));
            QCOMPARE(detailsItem(scene, "sensor_fixture-cpu"), row.data());
            QCOMPARE(detailsItem(scene, "gpu_fixture-gpu"), adapter.data());
            QCOMPARE(item(scene.window, "detailsPane"), pane);
            QCOMPARE(scene.window->activeFocusItem(), focus.data());
            QCOMPARE(flick->property("contentY").toReal(), offset);
            QVERIFY(deckItem(scene)->property("detailsOpen").toBool());
            QCOMPARE(deckItem(scene)->property("detailsKind").toString(), QStringLiteral("hardware"));
        }
        auto changed = sensorFixture(8);
        changed.readings.removeAt(10);
        auto inserted = changed.readings[15]; inserted.itemKey = QStringLiteral("aaa-new-fixture");
        changed.readings.append(inserted); sensors->applySnapshot(changed);
        QVERIFY(waitForDetailsLayout(scene.window));
        QCOMPARE(detailsItem(scene, "sensor_fixture-cpu"), row.data());
        QVERIFY(flick->property("contentY").toReal() > 0);
        QVERIFY(flick->property("contentY").toReal() <= flick->property("contentHeight").toReal() - flick->height() + tolerance);
        QTest::keyClick(scene.window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!deckItem(scene)->property("detailsOpen").toBool(), 1500);
        QVERIFY(item(scene.window, "dashboardFlickable")->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(item(scene.window, "hardwareViewAllButton")->hasActiveFocus(), 1500);
        QVERIFY(scene.warnings.isEmpty());
    }

    void uplinkViewAllKeepsVpnAndInterfaceRowsWhileRefreshing()
    {
        Scene scene; QVERIFY(scene.load(QSize(840, 700)));
        auto *network = qobject_cast<NetworkModel *>(scene.model.networkModel());
        NetworkSnapshot snapshot; snapshot.sequence = 2; snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
        snapshot.summary = QStringLiteral("Injected large interface inventory");
        for (int i = 0; i < 64; ++i)
            snapshot.interfaces.append({i == 0 ? QStringLiteral("workstation") : QStringLiteral("fixture-interface-%1").arg(i),
                QStringLiteral("Fixture interface %1").arg(i), QStringLiteral("192.0.2.24"), QStringLiteral("Injected adapter details"), i + 1, true});
        network->applySnapshot(snapshot); network->vpnModel()->applySnapshot(vpnFixture(1));
        QVERIFY(openDetails(scene, QStringLiteral("uplink")));
        QCOMPARE(namedRows(item(scene.window, "detailsPane"), QStringLiteral("vpnDevice_")).size(), 16);
        QCOMPARE(namedRows(item(scene.window, "detailsPane"), QStringLiteral("networkDevice_")).size(), 64);
        QPointer<QQuickItem> peer = detailsItem(scene, "vpnDevice_fixture-vpn-000");
        QPointer<QQuickItem> device = detailsItem(scene, "networkDevice_workstation");
        auto *flick = detailsItem(scene, "detailsFlickable");
        QVERIFY(peer && device && flick);
        QVERIFY(flick->property("contentHeight").toReal() > flick->height() * 2);
        QVERIFY(flick->setProperty("contentY", 1000.0)); flick->forceActiveFocus(Qt::OtherFocusReason);
        QPointer<QQuickItem> focus = scene.window->activeFocusItem();
        auto peers = vpnFixture(2); peers.readings[0].displayName = QStringLiteral("Updated peer <plain text>");
        network->vpnModel()->applySnapshot(peers);
        snapshot.sequence = 3; snapshot.interfaces[0].up = false; network->applySnapshot(snapshot);
        QTRY_COMPARE_WITH_TIMEOUT(item(peer, "deviceName")->property("text").toString(), peers.readings[0].displayName, 1500);
        QVERIFY(waitForDetailsLayout(scene.window));
        QCOMPARE(detailsItem(scene, "vpnDevice_fixture-vpn-000"), peer.data());
        QCOMPARE(detailsItem(scene, "networkDevice_workstation"), device.data());
        QCOMPARE(flick->property("contentY").toReal(), qreal(1000));
        QCOMPARE(scene.window->activeFocusItem(), focus.data());
        QVERIFY(deckItem(scene)->property("detailsOpen").toBool());
        QVERIFY(scene.warnings.isEmpty());
    }

    void explicitDetailsKindSwitchResetsScrollAndUnloadsPreviousContent()
    {
        Scene scene; QVERIFY(scene.load(QSize(800, 600)));
        qobject_cast<SensorModel *>(scene.model.sensorModel())->applySnapshot(sensorFixture(2));
        QVERIFY(openDetails(scene, QStringLiteral("hardware")));
        auto *flick = detailsItem(scene, "detailsFlickable");
        QVERIFY(flick && flick->setProperty("contentY", 500.0));
        QPointer<QQuickItem> oldRow = detailsItem(scene, "sensor_fixture-cpu");
        QVERIFY(oldRow);
        auto *opener = item(scene.window, "uplinkViewAllButton");
        QVERIFY(QMetaObject::invokeMethod(deckItem(scene), "openDetails", Q_ARG(QVariant, QStringLiteral("uplink")),
            Q_ARG(QVariant, QVariant::fromValue(static_cast<QObject *>(opener)))));
        QTRY_COMPARE_WITH_TIMEOUT(deckItem(scene)->property("detailsKind").toString(), QStringLiteral("uplink"), 1500);
        QVERIFY(waitForDetailsLayout(scene.window));
        QCOMPARE(flick->property("contentY").toReal(), qreal(0));
        QTRY_VERIFY_WITH_TIMEOUT(oldRow.isNull(), 1500);
        QVERIFY(!detailsItem(scene, "sensor_fixture-cpu"));
        QVERIFY(scene.warnings.isEmpty());
    }

    void expandedUplinkRedactionHidesAddressesAndPeerIdentity()
    {
        Scene scene; QVERIFY(scene.load(QSize(800, 600)));
        auto *network = qobject_cast<NetworkModel *>(scene.model.networkModel());
        network->vpnModel()->applySnapshot(vpnFixture(1));
        QVERIFY(scene.window->setProperty("redactIdentity", true));
        QVERIFY(openDetails(scene, QStringLiteral("uplink")));
        const auto labels = namedRows(item(scene.window, "detailsPane"), QString());
        for (auto *label : labels) {
            const auto text = label->property("text").toString();
            QVERIFY(!text.contains(QStringLiteral("192.0.2.")));
            QVERIFY(!text.contains(QStringLiteral("Fixture peer")));
        }
        QVERIFY(scene.warnings.isEmpty());
    }

    void allViewAllButtonsOpenOneBoundedSurface_data()
    {
        QTest::addColumn<QString>("kind");
        for (const auto &kind : {QStringLiteral("hardware"), QStringLiteral("uplink"), QStringLiteral("workspace"), QStringLiteral("health")})
            QTest::newRow(qPrintable(kind)) << kind;
    }
    void allViewAllButtonsOpenOneBoundedSurface()
    {
        QFETCH(QString, kind);
        Scene scene; QVERIFY(scene.load(QSize(320, 220)));
        const int windowsBefore = QGuiApplication::allWindows().size();
        QVERIFY(openDetails(scene, kind));
        QCOMPARE(QGuiApplication::allWindows().size(), windowsBefore);
        const auto openerName = (kind + QStringLiteral("ViewAllButton")).toLatin1();
        auto *close = detailsItem(scene, "detailsCloseButton");
        QVERIFY(close);
        close->forceActiveFocus(Qt::OtherFocusReason);
        QTest::keyClick(scene.window, Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(!deckItem(scene)->property("detailsOpen").toBool(), 1500);
        QTRY_VERIFY_WITH_TIMEOUT(item(scene.window, openerName.constData())->hasActiveFocus(), 1500);
        QVERIFY(scene.warnings.isEmpty());
    }

    void restoredBarsUseResponsiveSpaceAndRemainBounded()
    {
        QQmlEngine engine; QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        QQmlComponent compactComponent(&engine, QUrl(QStringLiteral("qrc:/DesktopMonitor/CompactUsageRow.qml")));
        QVERIFY2(compactComponent.isReady(), qPrintable(compactComponent.errorString()));
        std::unique_ptr<QObject> compactObject(compactComponent.createWithInitialProperties({
            {QStringLiteral("label"), QStringLiteral("GPU-0")}, {QStringLiteral("value"), 23.78}, {QStringLiteral("width"), 480.0}}));
        auto *compact = qobject_cast<QQuickItem *>(compactObject.get()); QVERIFY(compact);
        QQuickWindow window; window.resize(800, 600); compact->setParentItem(window.contentItem()); window.show();
        auto *track = item(compact, "usageTrack"); auto *value = item(compact, "metricValue");
        QVERIFY(track && value);
        QTest::qWait(50);
        const qreal initialWidth = track->width();
        QVERIFY(initialWidth > 160);
        QVERIFY(track->height() >= 18 - tolerance);
        QVERIFY(compact->setProperty("width", 640.0)); QTest::qWait(30);
        QVERIFY(track->width() > initialWidth + 100);
        QVERIFY(track->x() >= -tolerance && track->x() + track->width() <= compact->width() + tolerance);
        QCOMPARE(value->property("text").toString(), QStringLiteral("023.78%"));
        for (const qreal scale : {qreal(1), qreal(1.4)}) {
            QVERIFY(compact->setProperty("fontScale", scale));
            QVERIFY(compact->setProperty("width", 240.0)); QTest::qWait(30);
            QVERIFY(compact->property("stacked").toBool());
            QVERIFY(std::abs(track->width() - compact->width()) <= tolerance);
            QVERIFY(track->height() >= 18 * scale - tolerance);
            QVERIFY(value->property("paintedWidth").toReal() <= value->width() + tolerance);
            QVERIFY(value->property("paintedHeight").toReal() <= value->height() + tolerance);
        }
        QQmlComponent detailComponent(&engine, QUrl(QStringLiteral("qrc:/DesktopMonitor/UsageMeter.qml")));
        QVERIFY2(detailComponent.isReady(), qPrintable(detailComponent.errorString()));
        std::unique_ptr<QObject> detailObject(detailComponent.createWithInitialProperties({
            {QStringLiteral("label"), QStringLiteral("GPU-0")}, {QStringLiteral("value"), 23.78}, {QStringLiteral("width"), 640.0}}));
        auto *detail = qobject_cast<QQuickItem *>(detailObject.get()); QVERIFY(detail);
        detail->setParentItem(window.contentItem()); detail->setY(200); QTest::qWait(30);
        auto *detailTrack = item(detail, "usageTrack"); QVERIFY(detailTrack);
        QVERIFY(detailTrack->width() >= 250);
        QVERIFY(detailTrack->x() >= -tolerance && detailTrack->x() + detailTrack->width() <= detail->width() + tolerance);
        QVERIFY(detail->setProperty("fontScale", 1.4)); QVERIFY(detail->setProperty("width", 240.0)); QTest::qWait(30);
        QVERIFY(detailTrack->width() > 0 && detailTrack->width() <= detail->width() + tolerance);
        QVERIFY(detailTrack->height() >= 18 * 1.4 - tolerance);
        QVERIFY(warnings.isEmpty()); window.close();
    }

    void compactLabelsAndBrandingMatchTheDesktopPresentation()
    {
        Scene scene; QVERIFY(scene.load(QSize(1920, 1036)));
        SensorSnapshot snapshot; snapshot.sequence = 2; snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
        const QStringList keys{QStringLiteral("fixture-cpu"), QStringLiteral("fixture-graphics"), QStringLiteral("fixture-wireless"), QStringLiteral("fixture-fan")};
        const QStringList drivers{QStringLiteral("k10temp"), QStringLiteral("amdgpu"), QStringLiteral("iwlwifi"), QStringLiteral("thinkpad")};
        const QStringList labels{QStringLiteral("Tctl"), QStringLiteral("edge"), QStringLiteral("temp"), QStringLiteral("fan1")};
        const QStringList captions{QStringLiteral("Processor Temp."), QStringLiteral("Graphics Temp."), QStringLiteral("Wi-Fi Adapter Temp."), QStringLiteral("Cooling Fan")};
        for (int i = 0; i < keys.size(); ++i) {
            RawSensorReading reading; reading.itemKey = keys[i]; reading.driver = drivers[i]; reading.label = labels[i];
            reading.kind = i == 3 ? QStringLiteral("fan") : QStringLiteral("temperature");
            reading.source = QStringLiteral("Injected label fixture");
            reading.available = true; reading.rawValue = i == 3 ? 2200 : 42000 + i * 1000; snapshot.readings.append(reading);
        }
        qobject_cast<SensorModel *>(scene.model.sensorModel())->applySnapshot(snapshot);
        checkGeometry(scene);
        QCOMPARE(item(scene.window, "appTitleLabel")->property("text").toString(), QStringLiteral("KHALIBUR TECHNOLOGIES"));
        QCOMPARE(item(scene.window, "previewGpu_fixture-gpu")->property("label").toString(), QStringLiteral("GPU-0"));
        for (int i = 0; i < keys.size(); ++i) {
            const auto name = (QStringLiteral("previewSensor_") + keys[i]).toLatin1();
            auto *row = item(scene.window, name.constData()); QVERIFY(row);
            bool captionVisible = false;
            for (auto *child : namedRows(row, QString()))
                if (child->property("text").toString() == captions[i] && child->isVisible()) captionVisible = true;
            QVERIFY2(captionVisible, qPrintable(captions[i]));
        }
        QVERIFY(scene.warnings.isEmpty());
    }

    void pointerExplanationTogglesStayInsideTheOpenDetailsPane()
    {
        Scene scene; QVERIFY(scene.load(QSize(840, 700)));
        auto *sensors = qobject_cast<SensorModel *>(scene.model.sensorModel());
        sensors->applySnapshot(sensorFixture(2, 32));
        QVERIFY(openDetails(scene, QStringLiteral("hardware")));
        QPointer<QQuickItem> pane = item(scene.window, "detailsPane");
        QPointer<QQuickItem> flick = detailsItem(scene, "detailsFlickable");
        QPointer<QQuickItem> loader = detailsItem(scene, "detailsContentLoader");
        QPointer<QQuickItem> toggle = detailsItem(scene, "sensorDetailsToggle");
        QPointer<QQuickItem> section = detailsItem(scene, "sensorSection");
        QPointer<QQuickItem> panel = detailsItem(scene, "detailsPanelSurface");
        QPointer<QQuickItem> sensor = detailsItem(scene, "sensor_fixture-cpu");
        QPointer<QQuickItem> gpu = detailsItem(scene, "gpu_fixture-gpu");
        QVERIFY(pane && flick && loader && toggle && section && panel && sensor && gpu);
        QPointer<QObject> loaded = qvariant_cast<QObject *>(loader->property("item")); QVERIFY(loaded);
        const auto sameContent = [&] {
            return pane && flick && loader && toggle && section && panel && loaded && sensor && gpu
                && deckItem(scene)->property("detailsOpen").toBool() && deckItem(scene)->property("detailsKind").toString() == QStringLiteral("hardware")
                && item(scene.window, "detailsPane") == pane.data() && qvariant_cast<QObject *>(loader->property("item")) == loaded.data()
                && detailsItem(scene, "sensor_fixture-cpu") == sensor.data() && detailsItem(scene, "gpu_fixture-gpu") == gpu.data();
        };
        const auto clickToggle = [&] {
            if (!sameContent()) return false;
            auto *content = qvariant_cast<QQuickItem *>(flick->property("contentItem"));
            if (!content) return false;
            const auto bounds = toggle->mapRectToItem(content, QRectF(0, 0, toggle->width(), toggle->height()));
            const qreal maximum = std::max(qreal(0), flick->property("contentHeight").toReal() - flick->height());
            if (!flick->setProperty("contentY", std::floor(std::clamp(bounds.top() - flick->height() / 3, qreal(0), maximum)))
                || !waitForDetailsLayout(scene.window) || !sameContent()) return false;
            const auto visible = toggle->mapRectToItem(flick, QRectF(0, 0, toggle->width(), toggle->height()));
            if (visible.top() < 0 || visible.bottom() > flick->height()) return false;
            QTest::mouseClick(scene.window, Qt::LeftButton, Qt::NoModifier,
                toggle->mapToScene(QPointF(toggle->width() / 2, toggle->height() / 2)).toPoint());
            return true;
        };
        QVERIFY(section->property("detailsVisible").toBool());
        for (const bool visible : {false, true, false}) {
            QVERIFY(clickToggle());
            QVERIFY(sameContent());
            QTRY_VERIFY_WITH_TIMEOUT(sameContent() && section->property("detailsVisible").toBool() == visible, 1500);
            const auto explanations = namedRows(pane, QStringLiteral("sensorDetail_"));
            QVERIFY(!explanations.isEmpty());
            for (auto *explanation : explanations) QCOMPARE(explanation->isVisible(), visible);
        }
        const qreal offset = flick->property("contentY").toReal();
        sensors->applySnapshot(sensorFixture(3, 32, 85000));
        QTRY_VERIFY_WITH_TIMEOUT(sameContent() && item(sensor, "metricValue")
            && item(sensor, "metricValue")->property("text").toString().contains(QStringLiteral("85")), 1500);
        QVERIFY(waitForDetailsLayout(scene.window)); QVERIFY(sameContent());
        QCOMPARE(flick->property("contentY").toReal(), offset);
        QVERIFY(!section->property("detailsVisible").toBool());
        for (const bool visible : {true, false}) {
            QVERIFY(clickToggle());
            QVERIFY(sameContent());
            QTRY_VERIFY_WITH_TIMEOUT(sameContent() && section->property("detailsVisible").toBool() == visible, 1500);
        }
        QTest::mouseClick(scene.window, Qt::LeftButton, Qt::NoModifier, panel->mapToScene(QPointF(5, 5)).toPoint());
        QTest::qWait(30); QVERIFY(sameContent());
        auto *outside = detailsItem(scene, "detailsBackdropTop"); QVERIFY(outside && outside->height() > 0);
        QTest::mouseClick(scene.window, Qt::LeftButton, Qt::NoModifier,
            outside->mapToScene(QPointF(outside->width() / 2, outside->height() / 2)).toPoint());
        QTRY_VERIFY_WITH_TIMEOUT(!deckItem(scene)->property("detailsOpen").toBool(), 1500);
        QVERIFY(item(scene.window, "dashboardFlickable")->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(item(scene.window, "hardwareViewAllButton")->hasActiveFocus(), 1500);
        QVERIFY(scene.warnings.isEmpty());
    }

    void usageMeterAvailability_data()
    {
        QTest::addColumn<QString>("componentName");
        QTest::addColumn<QVariant>("sample");
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("available");
        QTest::addColumn<qreal>("percentage");
        QTest::addColumn<int>("filledCells");
        struct Case { const char *name; QVariant sample; QString text; bool available; qreal percentage; int filledCells; };
        const QList<Case> cases{
            {"fractional", 12.345, QStringLiteral("012.35%"), true, 12.345, 2},
            {"zero", 0.0, QStringLiteral("000.00%"), true, 0, 0},
            {"sub-percent", 0.4, QStringLiteral("000.40%"), true, 0.4, 0},
            {"requested-example", 23.78, QStringLiteral("023.78%"), true, 23.78, 4},
            {"rounding-to-full", 99.995, QStringLiteral("100.00%"), true, 99.995, 16},
            {"full", 100.0, QStringLiteral("100.00%"), true, 100, 16},
            {"half-cell-to-even-zero", 3.125, QStringLiteral("003.13%"), true, 3.125, 0},
            {"one-and-half-to-even-two", 9.375, QStringLiteral("009.38%"), true, 9.375, 2},
            {"two-and-half-to-even-two", 15.625, QStringLiteral("015.63%"), true, 15.625, 2},
            {"fifteen-and-half-to-even-sixteen", 96.875, QStringLiteral("096.88%"), true, 96.875, 16},
            {"negative", -1.0, QStringLiteral("N/A"), false, 0, 0},
            {"above-full", 101.0, QStringLiteral("N/A"), false, 0, 0},
            {"nan", std::numeric_limits<double>::quiet_NaN(), QStringLiteral("N/A"), false, 0, 0},
            {"infinity", std::numeric_limits<double>::infinity(), QStringLiteral("N/A"), false, 0, 0},
            {"negative-infinity", -std::numeric_limits<double>::infinity(), QStringLiteral("N/A"), false, 0, 0},
            {"boolean", true, QStringLiteral("N/A"), false, 0, 0},
            {"text", QStringLiteral("25"), QStringLiteral("N/A"), false, 0, 0},
            {"null", QVariant::fromValue(nullptr), QStringLiteral("N/A"), false, 0, 0},
            {"missing", QVariant(), QStringLiteral("N/A"), false, 0, 0}
        };
        for (const auto &component : {QStringLiteral("UsageMeter"), QStringLiteral("CompactUsageRow")}) {
            for (const auto &test : cases) {
                const auto name = (component == QStringLiteral("UsageMeter") ? QString() : QStringLiteral("compact-")) + QString::fromLatin1(test.name);
                QTest::newRow(qPrintable(name)) << component << test.sample << test.text << test.available << test.percentage << test.filledCells;
            }
        }
    }

    void usageMeterAvailability()
    {
        QFETCH(QString, componentName);
        QFETCH(QVariant, sample);
        QFETCH(QString, text);
        QFETCH(bool, available);
        QFETCH(qreal, percentage);
        QFETCH(int, filledCells);
        QQmlEngine engine;
        QSignalSpy warnings(&engine, &QQmlEngine::warnings);
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/DesktopMonitor/%1.qml").arg(componentName)));
        QVERIFY2(component.isReady(), qPrintable(component.errorString()));
        QQuickWindow window;
        window.resize(320, 220);
        std::unique_ptr<QObject> object(component.createWithInitialProperties({{QStringLiteral("label"), QStringLiteral("CPU")},
                                                                             {QStringLiteral("value"), sample},
                                                                             {QStringLiteral("width"), 240.0}}));
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *meter = qobject_cast<QQuickItem *>(object.get());
        QVERIFY(meter);
        meter->setParentItem(window.contentItem());
        window.show();
        auto *value = item(meter, "metricValue");
        auto *track = item(meter, "usageTrack");
        auto *fill = item(meter, "usageFill");
        QVERIFY(value && track && fill);
        QTRY_COMPARE_WITH_TIMEOUT(value->property("text").toString(), text, 1500);
        QCOMPARE(meter->property(componentName == QStringLiteral("UsageMeter") ? "available" : "hasReading").toBool(), available);
        QCOMPARE(fill->isVisible(), available);
        QCOMPARE(track->property("cellCount").toInt(), 16);
        QCOMPARE(track->property("filledCells").toInt(), filledCells);
        QVERIFY(std::abs(fill->width() - track->width() * filledCells / 16) <= .01);
        if (available) {
            QCOMPARE(meter->property("value").toDouble(), percentage);
            QCOMPARE(track->property("value").toDouble(), percentage);
        }
        QVERIFY(track->width() > 0);
        QVERIFY(track->property("clip").toBool());
        QVERIFY(fill->property("clip").toBool());
        QVERIFY(fill->width() >= 0 && fill->width() <= track->width());
        QVERIFY(meter->setProperty("value", 56.789));
        QTRY_COMPARE_WITH_TIMEOUT(value->property("text").toString(), QStringLiteral("056.79%"), 1500);
        QCOMPARE(item(meter, "metricValue"), value);
        QCOMPARE(item(meter, "usageFill"), fill);
        QVERIFY(fill->isVisible());
        QCOMPARE(meter->property("value").toDouble(), 56.789);
        QCOMPARE(track->property("filledCells").toInt(), 9);
        QVERIFY(std::abs(fill->width() - track->width() * 9 / 16) <= .01);
        QVERIFY(meter->setProperty("value", 101.0));
        QTRY_COMPARE_WITH_TIMEOUT(value->property("text").toString(), QStringLiteral("N/A"), 1500);
        QVERIFY(!fill->isVisible());
        QCOMPARE(fill->width(), qreal(0));
        QVERIFY(warnings.isEmpty());
        window.close();
    }

    void diskActivityIsIndependentOfCapacityAndKeepsRowsAcrossRefreshes()
    {
        const auto text = [](QQuickItem *row) {
            auto *value = valueItem(row);
            return value ? value->property("text").toString() : QString();
        };
        Scene scene; QVERIFY(scene.load(QSize(1920, 1036)));
        auto *activity = qobject_cast<DiskActivityModel *>(scene.model.diskActivityModel()); QVERIFY(activity);
        QPointer<QQuickItem> preview = item(scene.window, "previewDiskActivity"); QVERIFY(preview);
        QVERIFY(waitForDeckLayout(scene.window));
        QCOMPARE(preview->property("label").toString(), QStringLiteral("DSK"));
        QCOMPARE(text(preview), QStringLiteral("N/A"));
        QVERIFY(!activity->aggregateAvailable());
        auto *storage = qobject_cast<StorageModel *>(scene.model.storageModel()); QVERIFY(storage);
        StorageSnapshot capacity; capacity.sequence = 1; capacity.collectedAtUtc = QDateTime::currentDateTimeUtc();
        capacity.system.available = true; capacity.system.percentage = 100; capacity.system.totalBytes = 1000;
        capacity.system.mountPoint = QStringLiteral("/"); capacity.system.device = QByteArrayLiteral("fixture-volume");
        capacity.system.fileSystemType = QByteArrayLiteral("ext4"); capacity.home = capacity.system;
        storage->applySnapshot(capacity);
        qobject_cast<SensorModel *>(scene.model.sensorModel())->applySnapshot(sensorFixture(2));
        activity->applySnapshot(diskActivityFixture(1, false));
        QVERIFY(openDetails(scene, QStringLiteral("hardware")));
        QPointer<QQuickItem> first = detailsItem(scene, "diskActivity_fixture-disk");
        QPointer<QQuickItem> second = detailsItem(scene, "diskActivity_fixture-disk-2");
        QPointer<QQuickItem> capacityRow = detailsItem(scene, "storage_system");
        QPointer<QQuickItem> flick = detailsItem(scene, "detailsFlickable");
        QPointer<QQuickItem> loader = detailsItem(scene, "detailsContentLoader");
        QVERIFY(first && second && capacityRow && flick && loader);
        QPointer<QObject> loaded = qvariant_cast<QObject *>(loader->property("item")); QVERIFY(loaded);
        QVERIFY(detailsItem(scene, "diskActivitySection"));
        QVERIFY(detailsItem(scene, "diskActivitySummary"));
        QCOMPARE(text(first), QStringLiteral("N/A"));
        QCOMPARE(text(preview), QStringLiteral("N/A"));
        QCOMPARE(text(capacityRow), QStringLiteral("100.00%"));
        activity->applySnapshot(diskActivityFixture(2));
        QTRY_COMPARE_WITH_TIMEOUT(text(preview), QStringLiteral("023.78%"), 1500);
        QTRY_COMPARE_WITH_TIMEOUT(text(first), QStringLiteral("023.78%"), 1500);
        QCOMPARE(text(second), QStringLiteral("000.40%"));
        QCOMPARE(text(capacityRow), QStringLiteral("100.00%"));
        QVERIFY(waitForDetailsLayout(scene.window));
        const qreal maximum = flick->property("contentHeight").toReal() - flick->height();
        QVERIFY(maximum > flick->height());
        flick->forceActiveFocus(Qt::OtherFocusReason);
        const qreal position = std::floor(maximum / 2);
        QVERIFY(flick->setProperty("contentY", position));
        activity->applySnapshot(diskActivityFixture(3, true, 56.789));
        QTRY_COMPARE_WITH_TIMEOUT(text(preview), QStringLiteral("056.79%"), 1500);
        QTRY_COMPARE_WITH_TIMEOUT(text(first), QStringLiteral("056.79%"), 1500);
        QVERIFY(waitForDetailsLayout(scene.window));
        QCOMPARE(item(scene.window, "previewDiskActivity"), preview.data());
        QCOMPARE(detailsItem(scene, "diskActivity_fixture-disk"), first.data());
        QCOMPARE(detailsItem(scene, "diskActivity_fixture-disk-2"), second.data());
        QCOMPARE(detailsItem(scene, "storage_system"), capacityRow.data());
        QVERIFY(loader && loaded && flick);
        QCOMPARE(qvariant_cast<QObject *>(loader->property("item")), loaded.data());
        QCOMPARE(flick->property("contentY").toReal(), position);
        QVERIFY(flick->hasActiveFocus());
        QCOMPARE(text(capacityRow), QStringLiteral("100.00%"));
        activity->applySnapshot(diskActivityFixture(4, false));
        QTRY_COMPARE_WITH_TIMEOUT(text(preview), QStringLiteral("N/A"), 1500);
        QCOMPARE(text(first), QStringLiteral("N/A"));
        QCOMPARE(text(capacityRow), QStringLiteral("100.00%"));
        QVERIFY(deckItem(scene)->property("detailsOpen").toBool());
        QVERIFY(scene.warnings.isEmpty());
    }

    void paddedPercentagesStayBoundedInOverviewAndViewAll_data()
    {
        QTest::addColumn<QSize>("size"); QTest::addColumn<qreal>("scale");
        QTest::newRow("wide") << QSize(1920, 1036) << qreal(1);
        QTest::newRow("wide-large-font") << QSize(1920, 1036) << qreal(1.4);
        QTest::newRow("narrow") << QSize(320, 640) << qreal(1);
        QTest::newRow("narrow-large-font") << QSize(320, 640) << qreal(1.4);
    }
    void paddedPercentagesStayBoundedInOverviewAndViewAll()
    {
        QFETCH(QSize, size); QFETCH(qreal, scale);
        Scene scene; QVERIFY(scene.load(size)); QVERIFY(scene.window->setProperty("fontScale", scale));
        auto *hardware = qobject_cast<HardwareModel *>(scene.model.hardwareModel());
        SystemSnapshot snapshot; snapshot.sequence = 1; snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
        snapshot.cpu = {true, 23.78, {}}; snapshot.memory = {true, .4, {}};
        snapshot.memoryTotalBytes = 100000; snapshot.memoryAvailableBytes = 99600;
        hardware->applySnapshot(snapshot);
        auto *storage = qobject_cast<StorageModel *>(scene.model.storageModel());
        StorageSnapshot volumes; volumes.sequence = 1; volumes.collectedAtUtc = snapshot.collectedAtUtc;
        volumes.system.available = true; volumes.system.percentage = 100; volumes.system.totalBytes = 1000;
        volumes.system.mountPoint = QStringLiteral("/"); volumes.system.device = "fixture-volume"; volumes.system.fileSystemType = "ext4";
        volumes.home = volumes.system; storage->applySnapshot(volumes);
        qobject_cast<DiskActivityModel *>(scene.model.diskActivityModel())->applySnapshot(diskActivityFixture(1));
        qobject_cast<GpuModel *>(scene.model.gpuModel())->applySnapshot(gpuFixture(2, 99.995));
        checkGeometry(scene);
        QPointer<QQuickItem> preview = item(scene.window, "previewHardware_cpu");
        QVERIFY(preview);
        auto *previewValue = item(preview, "metricValue");
        QVERIFY(previewValue);
        QTRY_COMPARE_WITH_TIMEOUT(previewValue->property("text").toString(), QStringLiteral("023.78%"), 1500);
        QCOMPARE(item(item(scene.window, "previewHardware_memory"), "metricValue")->property("text").toString(), QStringLiteral("000.40%"));
        QCOMPARE(item(item(scene.window, "previewGpu_fixture-gpu"), "metricValue")->property("text").toString(), QStringLiteral("100.00%"));
        QCOMPARE(item(item(scene.window, "previewDiskActivity"), "metricValue")->property("text").toString(), QStringLiteral("023.78%"));
        auto *previewTrack = item(preview, "usageTrack"); auto *previewFill = item(preview, "usageFill");
        QVERIFY(previewTrack && previewFill);
        QCOMPARE(previewTrack->property("filledCells").toInt(), 4);
        QCOMPARE(previewTrack->property("value").toDouble(), 23.78);
        QVERIFY(std::abs(previewFill->width() - previewTrack->width() * 4 / 16) <= .01);
        QVERIFY(openDetails(scene, QStringLiteral("hardware")));
        QPointer<QQuickItem> full = detailsItem(scene, "usage_cpu"); QVERIFY(full);
        auto *fullValue = item(full, "metricValue"); QVERIFY(fullValue);
        QCOMPARE(fullValue->property("text").toString(), QStringLiteral("023.78%"));
        QCOMPARE(item(detailsItem(scene, "usage_memory"), "metricValue")->property("text").toString(), QStringLiteral("000.40%"));
        QCOMPARE(valueItem(detailsItem(scene, "diskActivity_fixture-disk"))->property("text").toString(), QStringLiteral("023.78%"));
        QCOMPARE(valueItem(detailsItem(scene, "storage_system"))->property("text").toString(), QStringLiteral("100.00%"));
        QCOMPARE(item(detailsItem(scene, "gpu_fixture-gpu"), "metricValue")->property("text").toString(), QStringLiteral("100.00%"));
        auto *roundedTrack = item(detailsItem(scene, "gpu_fixture-gpu"), "usageTrack");
        auto *roundedFill = item(detailsItem(scene, "gpu_fixture-gpu"), "usageFill");
        QVERIFY(roundedTrack && roundedFill);
        QCOMPARE(roundedTrack->property("value").toDouble(), 99.995);
        QCOMPARE(roundedTrack->property("filledCells").toInt(), 16);
        QVERIFY(std::abs(roundedFill->width() - roundedTrack->width()) <= .01);
        snapshot.sequence = 2; snapshot.cpu.percentage = .4; hardware->applySnapshot(snapshot);
        QTRY_COMPARE_WITH_TIMEOUT(previewValue->property("text").toString(), QStringLiteral("000.40%"), 1500);
        QTRY_COMPARE_WITH_TIMEOUT(fullValue->property("text").toString(), QStringLiteral("000.40%"), 1500);
        QCOMPARE(item(scene.window, "previewHardware_cpu"), preview.data());
        QCOMPARE(detailsItem(scene, "usage_cpu"), full.data());
        QVERIFY(waitForDetailsLayout(scene.window));
        QList<QQuickItem *> values;
        auto *flick = detailsItem(scene, "detailsFlickable"); QVERIFY(flick);
        visualValues(qvariant_cast<QQuickItem *>(flick->property("contentItem")), values);
        QVERIFY(!values.isEmpty());
        for (auto *value : values) {
            QVERIFY(value->width() > 0);
            QVERIFY(value->property("paintedWidth").toReal() <= value->width() + tolerance);
            QVERIFY(value->property("paintedHeight").toReal() <= value->height() + tolerance);
            QVERIFY(!value->property("truncated").toBool());
        }
        QVERIFY(scene.warnings.isEmpty());
    }

    void liveHardwareUpdatesKeepRowsBindingsAndScrollPosition()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(360, 640)));
        QTRY_VERIFY_WITH_TIMEOUT(ready(scene), 1500);
        qobject_cast<SensorModel *>(scene.model.sensorModel())->applySnapshot(sensorFixture(2, 32));
        QVERIFY(openDetails(scene, QStringLiteral("hardware")));
        auto *model = qobject_cast<HardwareModel *>(scene.model.hardwareModel());
        QVERIFY(model);
        QPointer<QQuickItem> cpu = item(scene.window, "usage_cpu");
        QPointer<QQuickItem> memory = item(scene.window, "usage_memory");
        auto *cpuValue = item(cpu, "metricValue");
        auto *memoryValue = item(memory, "metricValue");
        QVERIFY(cpu && memory && cpuValue && memoryValue);
        QCOMPARE(cpuValue->property("text").toString(), QStringLiteral("N/A"));
        QCOMPARE(memoryValue->property("text").toString(), QStringLiteral("N/A"));
        scene.model.startHardware();
        QVERIFY(scene.model.hardwareStarted());
        QTRY_VERIFY_WITH_TIMEOUT(model->data(model->index(0), HardwareModel::AvailableRole).toBool(), 4000);
        QTRY_VERIFY_WITH_TIMEOUT(model->data(model->index(1), HardwareModel::AvailableRole).toBool(), 4000);
        QTRY_COMPARE_WITH_TIMEOUT(cpuValue->property("text").toString(),
                                 expectedPercent(model->data(model->index(0), HardwareModel::PercentageRole).toDouble()), 1500);
        QTRY_COMPARE_WITH_TIMEOUT(memoryValue->property("text").toString(),
                                 expectedPercent(model->data(model->index(1), HardwareModel::PercentageRole).toDouble()), 1500);
        auto *flick = detailsItem(scene, "detailsFlickable");
        QVERIFY(flick);
        QVERIFY(flick->setProperty("contentY", 120.0));
        QSignalSpy changes(model, &QAbstractItemModel::dataChanged);
        QTRY_VERIFY_WITH_TIMEOUT(!changes.isEmpty(), 2500);
        QCOMPARE(item(scene.window, "usage_cpu"), cpu.data());
        QCOMPARE(item(scene.window, "usage_memory"), memory.data());
        QCOMPARE(flick->property("contentY").toReal(), qreal(120));
        checkGeometry(scene);
        scene.model.stopHardware();
        QVERIFY(!scene.model.hardwareStarted());
        QTRY_COMPARE_WITH_TIMEOUT(cpuValue->property("text").toString(), QStringLiteral("N/A"), 1500);
        QTRY_COMPARE_WITH_TIMEOUT(memoryValue->property("text").toString(), QStringLiteral("N/A"), 1500);
        QVERIFY(scene.warnings.isEmpty());
    }

    void storageUpdatesKeepSystemDelegateAndScrollAcrossTopologyChanges()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(360, 640)));
        QTRY_VERIFY_WITH_TIMEOUT(ready(scene), 1500);
        qobject_cast<SensorModel *>(scene.model.sensorModel())->applySnapshot(sensorFixture(2, 32));
        QVERIFY(openDetails(scene, QStringLiteral("hardware")));
        auto *model = qobject_cast<StorageModel *>(scene.model.storageModel());
        QVERIFY(model);
        QPointer<QQuickItem> system = item(scene.window, "storage_system");
        QVERIFY(system);
        auto *value = item(system, "metricValue");
        QVERIFY(value);
        QCOMPARE(value->property("text").toString(), QStringLiteral("N/A"));
        StorageReading reading;
        reading.available = true;
        reading.percentage = 20;
        reading.totalBytes = 1000;
        reading.freeBytes = 800;
        reading.availableBytes = 750;
        reading.mountPoint = QStringLiteral("/");
        reading.device = "example-volume";
        reading.fileSystemType = "ext4";
        StorageSnapshot snapshot;
        snapshot.sequence = 1;
        snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
        snapshot.system = reading;
        snapshot.home = reading;
        model->applySnapshot(snapshot);
        QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 1, 1500);
        QTRY_COMPARE_WITH_TIMEOUT(value->property("text").toString(), QStringLiteral("020.00%"), 1500);
        QCOMPARE(item(scene.window, "storage_system"), system.data());
        QVERIFY(!item(scene.window, "storage_home"));
        QTest::qWait(30);
        auto *flick = detailsItem(scene, "detailsFlickable");
        QVERIFY(flick && flick->setProperty("contentY", 120.0));
        snapshot.sequence = 2;
        snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
        snapshot.system.percentage = snapshot.home.percentage = 40;
        snapshot.system.freeBytes = snapshot.home.freeBytes = 600;
        snapshot.system.availableBytes = snapshot.home.availableBytes = 550;
        model->applySnapshot(snapshot);
        QTRY_COMPARE_WITH_TIMEOUT(value->property("text").toString(), QStringLiteral("040.00%"), 1500);
        QCOMPARE(item(scene.window, "storage_system"), system.data());
        QCOMPARE(flick->property("contentY").toReal(), qreal(120));
        snapshot.sequence = 3;
        snapshot.home.mountPoint = QStringLiteral("/example-home");
        snapshot.home.device = "other-volume";
        snapshot.home.percentage = 60;
        snapshot.home.freeBytes = 400;
        snapshot.home.availableBytes = 350;
        model->applySnapshot(snapshot);
        QTRY_COMPARE_WITH_TIMEOUT(model->rowCount(), 2, 1500);
        QTRY_VERIFY_WITH_TIMEOUT(item(scene.window, "storage_home"), 1500);
        auto *homeValue = item(item(scene.window, "storage_home"), "metricValue");
        QVERIFY(homeValue);
        QTRY_COMPARE_WITH_TIMEOUT(homeValue->property("text").toString(), QStringLiteral("060.00%"), 1500);
        QCOMPARE(item(scene.window, "storage_system"), system.data());
        QCOMPARE(flick->property("contentY").toReal(), qreal(120));
        for (const auto &size : {QSize(800, 600), QSize(1920, 1036), QSize(320, 220)}) {
            scene.window->resize(size);
            QTRY_COMPARE_WITH_TIMEOUT(scene.window->size(), size, 1500);
            QTest::qWait(30);
            checkGeometry(scene);
            QCOMPARE(item(scene.window, "storage_system"), system.data());
        }
        snapshot.sequence = 4;
        snapshot.home.available = false;
        snapshot.home.error = QStringLiteral("Home volume temporarily unavailable");
        model->applySnapshot(snapshot);
        QTRY_COMPARE_WITH_TIMEOUT(homeValue->property("text").toString(), QStringLiteral("N/A"), 1500);
        QVERIFY(item(scene.window, "storageDetail_home")->property("text").toString().contains(snapshot.home.error));
        QVERIFY(scene.warnings.isEmpty());
    }

    void liveStorageReachesQmlWithoutUserConfigurationAndStopsCleanly()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(1280, 800)));
        QTRY_VERIFY_WITH_TIMEOUT(ready(scene), 1500);
        QVERIFY(openDetails(scene, QStringLiteral("hardware")));
        auto *model = qobject_cast<StorageModel *>(scene.model.storageModel());
        QVERIFY(model);
        QPointer<QQuickItem> system = item(scene.window, "storage_system");
        QVERIFY(system);
        auto *value = item(system, "metricValue");
        QVERIFY(value);
        scene.model.startStorage();
        QVERIFY(scene.model.storageStarted());
        QTRY_VERIFY_WITH_TIMEOUT(model->hasSnapshot(), 4500);
        QTRY_VERIFY_WITH_TIMEOUT(model->data(model->index(0), StorageModel::AvailableRole).toBool(), 1500);
        QTRY_COMPARE_WITH_TIMEOUT(value->property("text").toString(),
            expectedPercent(model->data(model->index(0), StorageModel::PercentageRole).toDouble()), 1500);
        QCOMPARE(item(scene.window, "storage_system"), system.data());
        QVERIFY(model->data(model->index(0), StorageModel::ObservedAtRole).toDateTime().isValid());
        checkGeometry(scene);
        scene.model.stopStorage();
        QVERIFY(!scene.model.storageStarted());
        QTRY_COMPARE_WITH_TIMEOUT(value->property("text").toString(), QStringLiteral("N/A"), 1500);
        QVERIFY(scene.warnings.isEmpty());
    }

    void networkChangesUpdateExistingDelegates()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(800, 600)));
        QTRY_VERIFY_WITH_TIMEOUT(ready(scene), 1500);
        QVERIFY(openDetails(scene, QStringLiteral("uplink")));
        auto *model = qobject_cast<NetworkModel *>(scene.model.networkModel());
        QPointer<QQuickItem> device = item(scene.window, "networkDevice_workstation");
        QVERIFY(model && device);
        auto *caption = item(device, "deviceName");
        QVERIFY(caption);
        const QString longerName = QStringLiteral("Development connection with an intentionally descriptive name <plain text> for responsive layout validation");
        NetworkSnapshot snapshot;
        snapshot.sequence = 2;
        snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
        snapshot.summary = QStringLiteral("Updated fixture inventory");
        snapshot.interfaces.append({QStringLiteral("workstation"), longerName, QStringLiteral("192.0.2.24"),
            QStringLiteral("Fixture interface"), 1, true});
        model->applySnapshot(snapshot);
        QTRY_COMPARE_WITH_TIMEOUT(caption->property("text").toString(), longerName, 1500);
        QVERIFY(device);
        QCOMPARE(item(scene.window, "networkDevice_workstation"), device.data());
        QVERIFY(!caption->property("truncated").toBool());
        scene.window->resize(360, 640);
        QTest::qWait(30);
        checkGeometry(scene);
        QCOMPARE(item(scene.window, "networkDevice_workstation"), device.data());
        QCOMPARE(caption->property("text").toString(), longerName);
        QVERIFY(caption->property("paintedWidth").toReal() <= caption->width() + tolerance);
        QVERIFY(caption->property("paintedHeight").toReal() <= caption->height() + tolerance);
        snapshot.sequence = 3;
        snapshot.interfaces[0].up = false;
        model->applySnapshot(snapshot);
        auto *badge = item(device, "deviceStatus");
        QVERIFY(badge);
        QTRY_COMPARE_WITH_TIMEOUT(badge->property("text").toString(), QStringLiteral("Down"), 1500);
        QVERIFY(badge->property("tone").value<QColor>() != QColor(QStringLiteral("#78e3b4")));
    }

    void sensorAndGpuUpdatesKeepDelegatesAndScrollPosition()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(360, 640)));
        QTRY_VERIFY_WITH_TIMEOUT(ready(scene), 1500);
        qobject_cast<SensorModel *>(scene.model.sensorModel())->applySnapshot(sensorFixture(2, 32));
        QVERIFY(openDetails(scene, QStringLiteral("hardware")));
        auto *sensors = qobject_cast<SensorModel *>(scene.model.sensorModel());
        auto *gpu = qobject_cast<GpuModel *>(scene.model.gpuModel());
        QPointer<QQuickItem> sensor = item(scene.window, "sensor_fixture-cpu");
        QPointer<QQuickItem> adapter = item(scene.window, "gpu_fixture-gpu");
        QVERIFY(sensors && gpu && sensor && adapter);
        auto *temperature = item(sensor, "metricValue");
        auto *percentage = item(adapter, "metricValue");
        QVERIFY(temperature && percentage);
        auto *toggle = item(scene.window, "sensorDetailsToggle");
        auto *detail = item(sensor, "sensorDetail_fixture-cpu");
        QVERIFY(toggle && detail);
        QVERIFY(detail->isVisible());
        toggle->forceActiveFocus(Qt::OtherFocusReason);
        QTest::keyClick(scene.window, Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(!detail->isVisible(), 1500);
        QTest::keyClick(scene.window, Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(detail->isVisible(), 1500);
        QCOMPARE(percentage->property("text").toString(), QStringLiteral("012.35%"));
        QVERIFY(temperature->property("text").toString().contains(QStringLiteral("52")));
        auto *flick = detailsItem(scene, "detailsFlickable");
        QVERIFY(flick && flick->setProperty("contentY", 120.0));
        GpuSnapshot gpuSnapshot;
        gpuSnapshot.sequence = 2;
        gpuSnapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
        gpuSnapshot.readings.append({QStringLiteral("fixture-gpu"), QStringLiteral("Example graphics adapter"), true, 0, QStringLiteral("Measured idle fixture")});
        gpu->applySnapshot(gpuSnapshot);
        const auto sensorSnapshot = sensorFixture(3, 32, 85000);
        sensors->applySnapshot(sensorSnapshot);
        QTRY_COMPARE_WITH_TIMEOUT(percentage->property("text").toString(), QStringLiteral("000.00%"), 1500);
        QTRY_VERIFY_WITH_TIMEOUT(temperature->property("text").toString().contains(QStringLiteral("85")), 1500);
        QCOMPARE(item(scene.window, "sensor_fixture-cpu"), sensor.data());
        QCOMPARE(item(scene.window, "gpu_fixture-gpu"), adapter.data());
        QCOMPARE(item(sensor, "sensorDetail_fixture-cpu"), detail);
        QVERIFY(detail->isVisible());
        QCOMPARE(flick->property("contentY").toReal(), qreal(120));
        QTest::qWait(30);
        checkGeometry(scene);
        toggle->forceActiveFocus(Qt::OtherFocusReason);
        QTest::keyClick(scene.window, Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(!detail->isVisible(), 1500);
        QVERIFY(scene.warnings.isEmpty());
    }

    void workspaceUpdatesPreserveIdentityBindingsClockAndScroll()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(320, 220)));
        QTRY_VERIFY_WITH_TIMEOUT(ready(scene), 1500);
        QVERIFY(openDetails(scene, QStringLiteral("workspace")));
        auto *workspace = qobject_cast<WorkspaceModel *>(scene.model.workspaceModel());
        QPointer<QQuickItem> greeting = detailsItem(scene, "workspaceUser");
        QPointer<QQuickItem> device = detailsItem(scene, "workspaceDevice");
        auto *deviceValue = item(device, "metricValue");
        auto *uptimeValue = item(detailsItem(scene, "workspaceUptime"), "metricValue");
        auto *clockValue = item(detailsItem(scene, "workspaceLocalTime"), "metricValue");
        QVERIFY(workspace && greeting && device && deviceValue && uptimeValue && clockValue);
        QVERIFY(greeting->property("text").toString().contains(workspace->displayName()));
        QCOMPARE(greeting->property("textFormat").toInt(), int(Qt::PlainText));
        QCOMPARE(deviceValue->property("text").toString(), workspace->deviceName());
        const auto previousClock = clockValue->property("text").toString();
        auto *flick = detailsItem(scene, "detailsFlickable");
        QVERIFY(flick && flick->setProperty("contentY", 120.0));
        WorkspaceSnapshot snapshot;
        snapshot.sequence = 2;
        snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
        snapshot.userAvailable = snapshot.deviceAvailable = snapshot.uptimeAvailable = true;
        snapshot.displayName = QStringLiteral("A longer Unicode account name <plain text> with Ω and multiple words to verify wrapping");
        snapshot.username = QStringLiteral("another-fixture-user");
        snapshot.deviceName = QStringLiteral("a-long-development-device-name-for-responsive-validation");
        snapshot.userDetail = QStringLiteral("Identity detail from fixture");
        snapshot.deviceDetail = QStringLiteral("Device detail from fixture");
        snapshot.uptimeSeconds = 183850;
        workspace->applySnapshot(snapshot);
        QCOMPARE(workspace->username(), snapshot.username);
        QCOMPARE(workspace->deviceName(), snapshot.deviceName);
        workspace->updateClock(QDateTime::fromString(QStringLiteral("2025-01-01T00:00:01Z"), Qt::ISODate));
        QTRY_VERIFY_WITH_TIMEOUT(greeting->property("text").toString().contains(workspace->displayName()), 1500);
        QTRY_COMPARE_WITH_TIMEOUT(deviceValue->property("text").toString(), workspace->deviceName(), 1500);
        QTRY_COMPARE_WITH_TIMEOUT(uptimeValue->property("text").toString(), workspace->uptimeText(), 1500);
        QTRY_VERIFY_WITH_TIMEOUT(clockValue->property("text").toString() != previousClock, 1500);
        QCOMPARE(detailsItem(scene, "workspaceUser"), greeting.data());
        QCOMPARE(detailsItem(scene, "workspaceDevice"), device.data());
        QCOMPARE(flick->property("contentY").toReal(), qreal(120));
        QTest::qWait(30);
        checkGeometry(scene);
        for (const auto &size : {QSize(800, 600), QSize(1920, 1036), QSize(320, 220)}) {
            scene.window->resize(size);
            QTRY_COMPARE_WITH_TIMEOUT(scene.window->size(), size, 1500);
            QTest::qWait(30);
            checkGeometry(scene);
            QCOMPARE(detailsItem(scene, "workspaceUser"), greeting.data());
        }
        QVERIFY(scene.warnings.isEmpty());
    }

    void workspaceCaptureRedactionHidesIdentityAndDetails()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(800, 600)));
        QTRY_VERIFY_WITH_TIMEOUT(ready(scene), 1500);
        QVERIFY(openDetails(scene, QStringLiteral("workspace")));
        auto *workspace = qobject_cast<WorkspaceModel *>(scene.model.workspaceModel());
        QVERIFY(workspace);
        QVERIFY(scene.window->setProperty("redactIdentity", true));
        auto *overviewGreeting = item(item(scene.window, "workspacePanel"), "workspaceUser");
        auto *overviewDevice = item(item(scene.window, "workspacePanel"), "workspaceDevice");
        QVERIFY(overviewGreeting && overviewDevice);
        QTRY_VERIFY_WITH_TIMEOUT(!overviewGreeting->property("text").toString().contains(workspace->displayName()), 1500);
        QVERIFY(!overviewDevice->property("text").toString().contains(workspace->deviceName()));
        auto *greeting = detailsItem(scene, "workspaceUser");
        auto *account = item(detailsItem(scene, "workspaceAccount"), "metricValue");
        auto *device = item(detailsItem(scene, "workspaceDevice"), "metricValue");
        auto *notice = detailsItem(scene, "workspacePrivacyNotice");
        QVERIFY(greeting && account && device && notice);
        QTRY_VERIFY_WITH_TIMEOUT(notice->isVisible(), 1500);
        QVERIFY(!greeting->property("text").toString().contains(workspace->displayName()));
        QVERIFY(!account->property("text").toString().contains(workspace->username()));
        QVERIFY(!device->property("text").toString().contains(workspace->deviceName()));
        QVERIFY(greeting->property("text").toString().contains(QStringLiteral("hidden")));
        QVERIFY(detailsItem(scene, "workspaceUserDetail")->property("text").toString().isEmpty());
        QVERIFY(detailsItem(scene, "workspaceDeviceDetail")->property("text").toString().isEmpty());
        QTest::qWait(30);
        checkGeometry(scene);
        QVERIFY(scene.window->setProperty("redactIdentity", false));
        QTRY_VERIFY_WITH_TIMEOUT(greeting->property("text").toString().contains(workspace->displayName()), 1500);
        QVERIFY(!notice->isVisible());
        QVERIFY(scene.warnings.isEmpty());
    }

    void liveWorkspaceReachesQmlAndStopsCleanly()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(1280, 800)));
        QVERIFY(openDetails(scene, QStringLiteral("workspace")));
        auto *workspace = qobject_cast<WorkspaceModel *>(scene.model.workspaceModel());
        QVERIFY(workspace);
        scene.model.startWorkspace();
        QVERIFY(scene.model.workspaceStarted());
        QTRY_VERIFY_WITH_TIMEOUT(workspace->hasSnapshot(), 4500);
        QTRY_COMPARE_WITH_TIMEOUT(item(detailsItem(scene, "workspaceUptime"), "metricValue")->property("text").toString(), workspace->uptimeText(), 1500);
        QTRY_COMPARE_WITH_TIMEOUT(item(detailsItem(scene, "workspaceLocalTime"), "metricValue")->property("text").toString(), workspace->localTimeText(), 1500);
        QVERIFY(!workspace->localTimeText().isEmpty());
        QTest::qWait(30);
        checkGeometry(scene);
        scene.model.stopWorkspace();
        QVERIFY(!scene.model.workspaceStarted());
        QTRY_COMPARE_WITH_TIMEOUT(item(detailsItem(scene, "workspaceUptime"), "metricValue")->property("text").toString(), QStringLiteral("Unavailable"), 1500);
        QVERIFY(scene.warnings.isEmpty());
    }

    void taskFiveProvidersReachQmlAndStopCleanly()
    {
        Scene scene;
        QVERIFY(scene.load(QSize(1280, 800)));
        auto *sensors = qobject_cast<SensorModel *>(scene.model.sensorModel());
        auto *gpu = qobject_cast<GpuModel *>(scene.model.gpuModel());
        auto *network = qobject_cast<NetworkModel *>(scene.model.networkModel());
        QVERIFY(sensors && gpu && network);
        scene.model.startSensors();
        scene.model.startGpu();
        scene.model.startNetwork();
        QTRY_VERIFY_WITH_TIMEOUT(sensors->hasSnapshot(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(gpu->hasSnapshot(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(network->hasSnapshot(), 5000);
        QVERIFY(scene.model.sensorStarted() && scene.model.gpuStarted() && scene.model.networkStarted());
        QTest::qWait(30);
        checkGeometry(scene);
        scene.model.stopNetwork();
        scene.model.stopGpu();
        scene.model.stopSensors();
        QVERIFY(!scene.model.sensorStarted() && !scene.model.gpuStarted() && !scene.model.networkStarted());
        QVERIFY(scene.warnings.isEmpty());
    }

};

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    Q_INIT_RESOURCE(monitor_ui);
    initializeDeckTestHost();
    LayoutTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "layout.moc"
