#include "LinuxSensorProvider.h"
#include "SensorModel.h"
#include "SensorMonitor.h"
#include "SensorProbe.h"

#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QSaveFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>
#include <QThread>
#include <QTimer>

#include <cstdio>
#include <utility>

namespace {
bool writeFile(const QString &path, const QByteArray &contents)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.commit();
}

struct Tree
{
    QTemporaryDir temporary;
    QString hwmon = temporary.filePath(QStringLiteral("class/hwmon"));
    QString thermal = temporary.filePath(QStringLiteral("class/thermal"));
    Tree() { QDir().mkpath(hwmon); QDir().mkpath(thermal); }
    QString chip(int number, const QString &driver, const QString &physical = QStringLiteral("cpu"))
    {
        const QString registration = QStringLiteral("hwmon") + QString::number(number);
        const QString target = temporary.filePath(QStringLiteral("devices/") + physical + QStringLiteral("/hwmon/") + registration);
        if (!QDir().mkpath(target) || !writeFile(QDir(target).filePath(QStringLiteral("name")), driver.toUtf8())
            || !QFile::link(target, QDir(hwmon).filePath(registration))) return {};
        return target;
    }
    QString zone(int number, const QByteArray &type, const QByteArray &value)
    {
        const QString name = QStringLiteral("thermal_zone") + QString::number(number);
        const QString target = temporary.filePath(QStringLiteral("devices/") + name);
        if (!QDir().mkpath(target) || !writeFile(QDir(target).filePath(QStringLiteral("type")), type)
            || !writeFile(QDir(target).filePath(QStringLiteral("temp")), value)
            || !QFile::link(target, QDir(thermal).filePath(name))) return {};
        return target;
    }
};

RawSensorReading reading(QString id = QStringLiteral("cpu"), qint64 value = 52000, QString driver = QStringLiteral("coretemp"))
{
    RawSensorReading r;
    r.itemKey = std::move(id);
    r.driver = std::move(driver);
    r.label = QStringLiteral("Package id 0");
    r.kind = QStringLiteral("temperature");
    r.source = QStringLiteral("fixture/temp1_input");
    r.available = true;
    r.rawValue = value;
    return r;
}

SensorSnapshot snapshot(quint64 sequence, QVector<RawSensorReading> readings)
{
    SensorSnapshot value;
    value.sequence = sequence;
    value.collectedAtUtc = QDateTime::currentDateTimeUtc();
    value.readings = std::move(readings);
    return value;
}
}

class SensorTest final : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { qRegisterMetaType<SensorSnapshot>(); QLocale::setDefault(QLocale::c()); }
    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }

    void discoveryHandlesUnitsZeroNegativeAndIndependentFaults()
    {
        Tree tree;
        const QString chip = tree.chip(3, QStringLiteral("board"));
        QVERIFY(!chip.isEmpty());
        QVERIFY(writeFile(QDir(chip).filePath("temp1_input"), "-12500"));
        QVERIFY(writeFile(QDir(chip).filePath("temp2_input"), "0"));
        QVERIFY(writeFile(QDir(chip).filePath("temp3_input"), "43000"));
        QVERIFY(writeFile(QDir(chip).filePath("temp3_fault"), "1"));
        QVERIFY(writeFile(QDir(chip).filePath("temp4_input"), "43000"));
        QVERIFY(writeFile(QDir(chip).filePath("temp4_enable"), "0"));
        QVERIFY(writeFile(QDir(chip).filePath("temp5_label"), "No input"));
        QVERIFY(writeFile(QDir(chip).filePath("fan1_input"), "0"));
        QVERIFY(writeFile(QDir(chip).filePath("fan2_input"), "1900"));
        const auto result = SensorProbe::collect(tree.hwmon, tree.thermal);
        QVERIFY(result.error.isEmpty());
        QCOMPARE(result.readings.size(), 7);
        QHash<QString, RawSensorReading> channels;
        for (const auto &r : result.readings) channels.insert(QFileInfo(r.source).fileName(), r);
        QVERIFY(channels["temp1_input"].available);
        QCOMPARE(channels["temp1_input"].rawValue, qint64(-12500));
        QCOMPARE(SensorModel::present(channels["temp1_input"]).valueText, QStringLiteral("-12.5°C"));
        QVERIFY(channels["temp2_input"].available);
        QCOMPARE(SensorModel::present(channels["temp2_input"]).valueText, QStringLiteral("0.0°C"));
        QVERIFY(!channels["temp3_input"].available && !channels["temp4_input"].available && !channels["temp5_input"].available);
        QCOMPARE(SensorModel::present(channels["fan1_input"]).valueText, QStringLiteral("0 RPM"));
        QCOMPARE(SensorModel::present(channels["fan1_input"]).statusText, QStringLiteral("Stopped"));
        QVERIFY(SensorModel::present(channels["fan2_input"]).statusText.isEmpty());
    }

    void invalidInputsAndFlags_data()
    {
        QTest::addColumn<QByteArray>("input");
        for (const auto &value : {QByteArray(), QByteArray("NaN"), QByteArray("42000.5"), QByteArray("inf"),
                                  QByteArray("-273151"), QByteArray("1000001"), QByteArray("9223372036854775808")}) {
            QTest::newRow(value.isEmpty() ? "empty" : value.constData()) << value;
        }
    }

    void invalidInputsAndFlags()
    {
        QFETCH(QByteArray, input);
        Tree tree;
        const auto chip = tree.chip(0, "board");
        QVERIFY(writeFile(QDir(chip).filePath("temp1_input"), input));
        QVERIFY(writeFile(QDir(chip).filePath("fan1_input"), "-1"));
        const auto result = SensorProbe::collect(tree.hwmon, tree.thermal);
        QCOMPARE(result.readings.size(), 2);
        for (const auto &r : result.readings) { QVERIFY(!r.available); QVERIFY(!r.error.isEmpty()); }
        QVERIFY(writeFile(QDir(chip).filePath("temp1_input"), "42000"));
        QVERIFY(writeFile(QDir(chip).filePath("temp1_fault"), "broken"));
        QVERIFY(!SensorProbe::collect(tree.hwmon, tree.thermal).readings.last().available);
    }

    void stableIdsSurviveRegistrationAndLabelsAndAliases()
    {
        Tree tree;
        const auto chip = tree.chip(2, "coretemp");
        QVERIFY(writeFile(QDir(chip).filePath("temp1_input"), "44000"));
        QVERIFY(writeFile(QDir(chip).filePath("temp1_label"), "Package id 0"));
        QVERIFY(QFile::link(chip, QDir(tree.hwmon).filePath("hwmon8")));
        const auto before = SensorProbe::collect(tree.hwmon, tree.thermal);
        QCOMPARE(before.readings.size(), 1);
        QVERIFY(QFile::remove(QDir(tree.hwmon).filePath("hwmon2")));
        QVERIFY(QFile::remove(QDir(tree.hwmon).filePath("hwmon8")));
        QDir parent = QFileInfo(chip).dir();
        QVERIFY(parent.rename("hwmon2", "hwmon19"));
        const auto renamed = parent.filePath("hwmon19");
        QVERIFY(QFile::link(renamed, QDir(tree.hwmon).filePath("hwmon19")));
        QVERIFY(writeFile(QDir(renamed).filePath("temp1_label"), "Changed label"));
        QVERIFY(writeFile(QDir(renamed).filePath("temp1_input"), "45500"));
        const auto after = SensorProbe::collect(tree.hwmon, tree.thermal);
        QCOMPARE(after.readings.size(), 1);
        QCOMPARE(after.readings.first().itemKey, before.readings.first().itemKey);
        QCOMPARE(after.readings.first().rawValue, qint64(45500));
        QCOMPARE(after.readings.first().label, QStringLiteral("Changed label"));
    }

    void legacyAndDifferentDevicesAreNotDuplicateChannels()
    {
        Tree tree;
        const auto first = tree.chip(1, "nvme", "disk-a");
        const auto second = tree.chip(2, "nvme", "disk-b");
        QVERIFY(writeFile(QDir(first).filePath("temp1_input"), "42000"));
        QVERIFY(writeFile(QDir(second).filePath("temp1_input"), "43000"));
        const auto old = tree.temporary.filePath("legacy");
        QVERIFY(QDir().mkpath(old));
        QVERIFY(QFile::link(old, QDir(first).filePath("device")));
        QVERIFY(writeFile(QDir(old).filePath("temp1_input"), "99000"));
        QVERIFY(writeFile(QDir(old).filePath("fan1_input"), "1234"));
        const auto result = SensorProbe::collect(tree.hwmon, tree.thermal);
        QCOMPARE(result.readings.size(), 3);
        int temperatures = 0;
        for (const auto &r : result.readings) {
            if (r.kind == "temperature") { ++temperatures; QVERIFY(r.rawValue == 42000 || r.rawValue == 43000); }
        }
        QCOMPARE(temperatures, 2);
    }

    void directPhysicalLayoutAlsoIgnoresRegistrationNumbers()
    {
        Tree tree;
        const QString physical = tree.temporary.filePath("devices/direct-device");
        const QString old = QDir(physical).filePath("hwmon1");
        QVERIFY(QDir().mkpath(old));
        QVERIFY(writeFile(QDir(old).filePath("name"), "nvme"));
        QVERIFY(writeFile(QDir(old).filePath("temp1_input"), "44000"));
        QVERIFY(QFile::link(old, QDir(tree.hwmon).filePath("hwmon1")));
        const auto before = SensorProbe::collect(tree.hwmon, tree.thermal);
        QCOMPARE(before.readings.size(), 1);
        QVERIFY(QFile::remove(QDir(tree.hwmon).filePath("hwmon1")));
        QVERIFY(QDir(physical).rename("hwmon1", "hwmon22"));
        QVERIFY(QFile::link(QDir(physical).filePath("hwmon22"), QDir(tree.hwmon).filePath("hwmon22")));
        const auto after = SensorProbe::collect(tree.hwmon, tree.thermal);
        QCOMPARE(after.readings.size(), 1);
        QCOMPARE(after.readings.first().itemKey, before.readings.first().itemKey);
    }

    void unparentedVirtualRegistrationsAreNotInventedAsOneChip()
    {
        Tree tree;
        for (int i = 0; i < 2; ++i) {
            const QString name = QStringLiteral("hwmon%1").arg(i);
            const QString target = tree.temporary.filePath("devices/virtual/hwmon/" + name);
            QVERIFY(QDir().mkpath(target));
            QVERIFY(writeFile(QDir(target).filePath("name"), "virtual"));
            QVERIFY(writeFile(QDir(target).filePath("temp1_input"), "44000"));
            QVERIFY(QFile::link(target, QDir(tree.hwmon).filePath(name)));
        }
        const auto result = SensorProbe::collect(tree.hwmon, tree.thermal);
        QCOMPARE(result.readings.size(), 2);
        QVERIFY(result.readings[0].itemKey != result.readings[1].itemKey);
    }

    void thermalFallbackDeduplicatesOnlyProvenMirrorsAndInheritsSafeTrips()
    {
        Tree tree;
        const auto zone = tree.zone(1, "acpitz", "44000");
        QVERIFY(writeFile(QDir(zone).filePath("trip_point_0_type"), "critical"));
        QVERIFY(writeFile(QDir(zone).filePath("trip_point_0_temp"), "128000"));
        QVERIFY(writeFile(QDir(zone).filePath("trip_point_1_type"), "passive"));
        QVERIFY(writeFile(QDir(zone).filePath("trip_point_1_temp"), "50000"));
        const auto chip = QDir(zone).filePath("hwmon/hwmon4");
        QVERIFY(QDir().mkpath(chip));
        QVERIFY(writeFile(QDir(chip).filePath("name"), "acpitz"));
        QVERIFY(writeFile(QDir(chip).filePath("temp1_input"), "44000"));
        QVERIFY(QFile::link(chip, QDir(tree.hwmon).filePath("hwmon4")));
        QVERIFY(!tree.zone(2, "another", "44000").isEmpty());
        auto result = SensorProbe::collect(tree.hwmon, tree.thermal);
        QCOMPARE(result.readings.size(), 2);
        const auto mirrored = result.readings.first();
        QVERIFY(mirrored.itemKey.startsWith("hwmon:"));
        QVERIFY(mirrored.hasCritical);
        QCOMPARE(mirrored.criticalMilliC, qint64(128000));
        QVERIFY(!mirrored.hasHigh);
        // Thermal mode is not a sensor enable flag.
        const auto secondZone = tree.temporary.filePath("devices/thermal_zone2");
        QVERIFY(writeFile(QDir(secondZone).filePath("mode"), "disabled"));
        result = SensorProbe::collect(tree.hwmon, tree.thermal);
        QVERIFY(result.readings.last().available);
        // Multiple channels must not inherit one zone's trips.
        QVERIFY(writeFile(QDir(chip).filePath("temp2_input"), "46000"));
        result = SensorProbe::collect(tree.hwmon, tree.thermal);
        for (const auto &r : result.readings) if (r.itemKey.startsWith("hwmon:")) QVERIFY(!r.hasCritical);
    }

    void adcThermistorConversionsAreNotInvented()
    {
        Tree tree;
        const auto chip = tree.chip(0, "vt1211");
        QVERIFY(writeFile(QDir(chip).filePath("temp1_input"), "800"));
        QVERIFY(writeFile(QDir(chip).filePath("temp2_input"), "43000"));
        const auto board = tree.chip(1, "unknown", "board");
        QVERIFY(writeFile(QDir(board).filePath("temp1_input"), "800"));
        QVERIFY(writeFile(QDir(board).filePath("temp1_type"), "4"));
        const auto it87 = tree.chip(2, "it87", "known-board");
        QVERIFY(writeFile(QDir(it87).filePath("temp1_input"), "43000"));
        QVERIFY(writeFile(QDir(it87).filePath("temp1_type"), "4"));
        const auto result = SensorProbe::collect(tree.hwmon, tree.thermal);
        int valid = 0;
        int unsupported = 0;
        for (const auto &r : result.readings) {
            if (r.available) ++valid;
            else if (r.error.contains("conversion")) ++unsupported;
        }
        QCOMPARE(valid, 2);
        QCOMPARE(unsupported, 2);
    }

    void inventoryAndReadsAreCappedAndMissingTreesAreHonest()
    {
        Tree tree;
        const auto empty = SensorProbe::collect(tree.hwmon, tree.thermal);
        QVERIFY(empty.error.isEmpty()); QVERIFY(empty.readings.isEmpty());
        QVERIFY(!SensorProbe::collect(tree.hwmon + "missing", tree.thermal + "missing").error.isEmpty());
        const auto chip = tree.chip(0, "board");
        for (int i = 1; i <= SensorProbe::maximumReadings + 1; ++i) {
            QVERIFY(writeFile(QDir(chip).filePath(QStringLiteral("temp%1_input").arg(i)), "42000"));
        }
        const auto capped = SensorProbe::collect(tree.hwmon, tree.thermal);
        QCOMPARE(capped.readings.size(), SensorProbe::maximumReadings);
        QVERIFY(capped.truncated);
        QVERIFY(writeFile(QDir(chip).filePath("temp1_input"), QByteArray(4097, '9')));
        bool rejected = false;
        for (const auto &r : SensorProbe::collect(tree.hwmon, tree.thermal).readings) {
            if (QFileInfo(r.source).fileName() == "temp1_input") rejected = !r.available;
        }
        QVERIFY(rejected);
    }

    void guidanceBoundaries_data()
    {
        QTest::addColumn<QString>("driver");
        QTest::addColumn<qint64>("value");
        QTest::addColumn<QString>("expected");
        const QList<QPair<QString, QList<int>>> profiles{{"coretemp", {70,85,95}}, {"amdgpu", {70,85,95}},
                                                        {"nvme", {55,65,75}}, {"acpitz", {65,80,95}}, {"board", {60,75,90}}};
        for (const auto &profile : profiles) {
            const QStringList states{"Normal*", "Warm*", "Hot*", "Critical*"};
            for (int i = 0; i < 3; ++i) {
                const QByteArray prefix = (profile.first + QString::number(i)).toUtf8();
                QTest::newRow((prefix + "below").constData()) << profile.first << qint64(profile.second[i] * 1000 - 1) << states[i];
                QTest::newRow((prefix + "at").constData()) << profile.first << qint64(profile.second[i] * 1000) << states[i + 1];
            }
        }
    }

    void guidanceBoundaries()
    {
        QFETCH(QString, driver); QFETCH(qint64, value); QFETCH(QString, expected);
        auto r = reading("a", value, driver);
        if (driver == "acpitz") { r.hasCritical = true; r.criticalMilliC = 128000; }
        const auto p = SensorModel::present(r);
        QVERIFY(p.available);
        QCOMPARE(p.statusText, expected);
        QVERIFY(p.detail.contains("Estimated"));
        QVERIFY(!p.statusTone.isEmpty());
    }

    void reportedLimitsAndUnavailableStatesAreNotEstimates()
    {
        auto r = reading();
        r.hasHigh = true; r.highMilliC = 80000;
        r.hasCritical = true; r.criticalMilliC = 100000;
        for (const auto &point : QList<QPair<qint64, QString>>{{69999,"Normal"}, {70000,"Warm"}, {80000,"Hot"}, {100000,"Critical"}}) {
            r.rawValue = point.first;
            const auto p = SensorModel::present(r);
            QCOMPARE(p.statusText, point.second);
            QVERIFY(!p.detail.contains("Estimated"));
        }
        r.hasCritical = false; r.rawValue = 200000;
        QCOMPARE(SensorModel::present(r).statusText, QStringLiteral("Hot"));
        QVERIFY(SensorModel::present(r).detail.contains("Critical cannot be determined"));
        r.hasHigh = false; r.hasCritical = true; r.criticalMilliC = 100000;
        r.rawValue = 80000; QCOMPARE(SensorModel::present(r).statusText, QStringLiteral("Warm"));
        r.rawValue = 90000; QCOMPARE(SensorModel::present(r).statusText, QStringLiteral("Hot"));
        r.hasHigh = true; r.highMilliC = 110000;
        QVERIFY(SensorModel::present(r).detail.contains("inconsistent"));
        r.available = false;
        QCOMPARE(SensorModel::present(r).valueText, QStringLiteral("Unavailable"));
        QVERIFY(!SensorModel::present(r).available);
        r.available = true; r.rawValue = -273151;
        QVERIFY(!SensorModel::present(r).available);
        QVERIFY(SensorModel::present(reading("wifi", 42000, "iwlwifi_1")).displayName.contains("Wi-Fi adapter"));
        QVERIFY(SensorModel::present(reading("firmware", 42000, "acpitz")).displayName.contains("Firmware sensor"));
    }

    void protocolIsStrictAndKeepsIdentityAndValues()
    {
        const auto original = snapshot(1, {reading("device:temp1", -12500)});
        const auto bytes = SensorProbe::encode(original);
        SensorSnapshot decoded;
        QString error;
        QVERIFY(SensorProbe::decode(bytes, decoded, error));
        QCOMPARE(decoded.readings.size(), 1);
        QCOMPARE(decoded.readings.first().rawValue, qint64(-12500));
        QCOMPARE(decoded.readings.first().itemKey, original.readings.first().itemKey);
        for (const auto &bad : {QByteArray(), QByteArray("{}"), QByteArray("no json"), QByteArray(SensorProbe::outputLimit + 1, 'x')}) {
            QVERIFY(!SensorProbe::decode(bad, decoded, error));
            QVERIFY(!error.isEmpty());
        }
        auto object = QJsonDocument::fromJson(bytes).object();
        auto rows = object.value("readings").toArray();
        rows.append(rows.first()); object.insert("readings", rows);
        QVERIFY(!SensorProbe::decode(QJsonDocument(object).toJson(), decoded, error));
        object = QJsonDocument::fromJson(bytes).object();
        rows = object.value("readings").toArray();
        auto row = rows.first().toObject(); row.insert("rawValue", 42); rows[0] = row; object.insert("readings", rows);
        QVERIFY(!SensorProbe::decode(QJsonDocument(object).toJson(), decoded, error));
    }

    void stableModelReconcilesIncrementallyAndExpires()
    {
        SensorModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QSignalSpy layouts(&model, &QAbstractItemModel::layoutChanged);
        QCOMPARE(model.rowCount(), 0);
        model.applySnapshot(snapshot(1, {reading("b")}));
        QCOMPARE(model.rowCount(), 1);
        const QPersistentModelIndex retained = model.index(0);
        model.applySnapshot(snapshot(2, {reading("a"), reading("b", 81000)}));
        QCOMPARE(retained.row(), 1);
        QCOMPARE(model.data(retained, SensorModel::ItemKeyRole).toString(), QStringLiteral("b"));
        QCOMPARE(model.data(retained, SensorModel::ValueTextRole).toString(), QStringLiteral("81.0°C"));
        model.applySnapshot(snapshot(3, {reading("b", 82000)}));
        QCOMPARE(retained.row(), 0);
        auto old = snapshot(2, {reading("b", 99000)});
        model.applySnapshot(old);
        QCOMPARE(model.data(retained, SensorModel::ValueTextRole).toString(), QStringLiteral("82.0°C"));
        auto delayed = snapshot(4, {reading("b", 98000)});
        delayed.collectedAtUtc = delayed.collectedAtUtc.addMSecs(-SensorModel::staleAfterMs - 1000);
        model.applySnapshot(delayed);
        QCOMPARE(model.data(retained, SensorModel::ValueTextRole).toString(), QStringLiteral("82.0°C"));
        auto current = snapshot(5, {reading("b", 83000)});
        model.applySnapshot(current);
        model.checkStale(current.collectedAtUtc.addMSecs(SensorModel::staleAfterMs + 1));
        QVERIFY(model.stale());
        QCOMPARE(model.data(retained, SensorModel::ValueTextRole).toString(), QStringLiteral("Unavailable"));
        model.applySnapshot(snapshot(6, {reading("b", 84000)}));
        QVERIFY(!model.stale());
        SensorSnapshot failed = snapshot(7, {}); failed.error = "Probe timed out";
        model.applySnapshot(failed);
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(retained, SensorModel::ValueTextRole).toString(), QStringLiteral("Unavailable"));
        model.markStopped(); model.reset();
        QVERIFY(!model.hasSnapshot());
        model.applySnapshot(snapshot(1, {}));
        QCOMPARE(model.rowCount(), 0);
        QVERIFY(model.summary().contains("no temperature or fan sensors"));
        QCOMPARE(resets.count(), 0); QCOMPARE(layouts.count(), 0);
    }

    void helperFailuresAreUnavailableAndBounded_data()
    {
        QTest::addColumn<QString>("mode");
        QTest::newRow("malformed") << QStringLiteral("--sensors-test-malformed");
        QTest::newRow("failed") << QStringLiteral("--sensors-test-failed");
        QTest::newRow("oversized") << QStringLiteral("--sensors-test-oversized");
        QTest::newRow("timeout") << QStringLiteral("--sensors-test-timeout");
    }

    void helperFailuresAreUnavailableAndBounded()
    {
        QFETCH(QString, mode);
        LinuxSensorProvider provider(mode, {}, 2000, nullptr, QCoreApplication::applicationFilePath());
        QSignalSpy emitted(&provider, &LinuxSensorProvider::snapshotReady);
        QElapsedTimer timer; timer.start();
        provider.sampleNow();
        QVERIFY(timer.elapsed() < 4500);
        QCOMPARE(emitted.count(), 1);
        const auto result = qvariant_cast<SensorSnapshot>(emitted.first().first());
        QVERIFY(!result.error.isEmpty()); QVERIFY(result.readings.isEmpty());
        QVERIFY(result.collectedAtUtc.isValid());
    }

    void workerControllerPollsRestartsAndDiscardsStoppedResults()
    {
        Tree tree;
        const auto chip = tree.chip(0, "coretemp");
        QVERIFY(writeFile(QDir(chip).filePath("temp1_input"), "44000"));
        SensorModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SensorMonitor monitor(&model, nullptr, tree.hwmon, tree.thermal, 30);
        monitor.start(); monitor.start();
        QVERIFY(monitor.isRunning());
        QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot() && model.rowCount() == 1, 3000);
        const QPersistentModelIndex index = model.index(0);
        QCOMPARE(model.data(index, SensorModel::ValueTextRole).toString(), QStringLiteral("44.0°C"));
        QVERIFY(writeFile(QDir(chip).filePath("temp1_input"), "45500"));
        QTRY_COMPARE_WITH_TIMEOUT(model.data(index, SensorModel::ValueTextRole).toString(), QStringLiteral("45.5°C"), 3000);
        monitor.stop(); monitor.stop();
        QVERIFY(!monitor.isRunning());
        QCoreApplication::processEvents();
        QCOMPARE(model.data(index, SensorModel::ValueTextRole).toString(), QStringLiteral("Unavailable"));
        monitor.start();
        QTRY_COMPARE_WITH_TIMEOUT(model.data(index, SensorModel::ValueTextRole).toString(), QStringLiteral("45.5°C"), 3000);
        monitor.stop();
        QVERIFY(index.isValid());
    }

    void realLinuxInventoryNeedsNoMachineConfiguration()
    {
        SensorModel model;
        SensorMonitor monitor(&model);
        monitor.start();
        QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(), 4500);
        // An empty inventory is valid on machines exposing no channels. Never
        // require a fan or fabricate a temperature to make a live test pass.
        QVERIFY(model.rowCount() <= SensorProbe::maximumReadings);
        QVERIFY(!model.summary().contains("could not start"));
        QVERIFY(!model.summary().contains("malformed"));
        for (int i = 0; i < model.rowCount(); ++i) {
            QVERIFY(!model.data(model.index(i), SensorModel::ItemKeyRole).toString().isEmpty());
            QVERIFY(!model.data(model.index(i), SensorModel::ValueTextRole).toString().isEmpty());
        }
        monitor.stop(); QVERIFY(!monitor.isRunning());
    }
};

int main(int argc, char *argv[])
{
    if (argc >= 2 && QByteArray(argv[1]).startsWith("--sensors-test-")) {
        QCoreApplication app(argc, argv);
        const QByteArray mode(argv[1]);
        if (mode == "--sensors-test-timeout") { QThread::sleep(10); return 0; }
        if (mode == "--sensors-test-failed") return 23;
        const QByteArray output = mode == "--sensors-test-oversized" ? QByteArray(SensorProbe::outputLimit + 1, 'x') : QByteArray("not json");
        QFile file;
        if (!file.open(stdout, QIODevice::WriteOnly)) return 2;
        file.write(output); file.flush(); return 0;
    }
    QGuiApplication app(argc, argv);
    SensorTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "sensors.moc"
