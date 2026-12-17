#include "DiskActivityModel.h"
#include "DiskActivityMonitor.h"
#include "DiskActivitySnapshot.h"
#include "LinuxDiskActivityProvider.h"

#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>
#include <QThread>

#include <atomic>
#include <cmath>
#include <limits>

namespace {
bool writeFile(const QString &path, const QByteArray &bytes)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}
QByteArray diskLine(const QByteArray &name, quint32 major, quint32 minor, quint64 busy,
                    quint64 weighted = 999999)
{
    // Eleven legacy statistics. io_ticks is stat field 10, not read/write or
    // weighted time. Keeping the other counters different detects a wrong index.
    return QByteArray::number(major) + ' ' + QByteArray::number(minor) + ' ' + name
        + " 10 1 20 30 40 2 50 60 0 " + QByteArray::number(busy) + ' '
        + QByteArray::number(weighted) + '\n';
}
class Fixture final {
public:
    Fixture() : sys(QDir(root.path()).filePath(QStringLiteral("class/block"))),
                stats(QDir(root.path()).filePath(QStringLiteral("proc/diskstats")))
    { QDir().mkpath(sys); }
    bool add(const QString &name, quint32 major, quint32 minor, bool partition = false,
             bool backingDevice = true, bool virtualPath = false, const QByteArray &diskseq = "1")
    {
        const QString base = virtualPath ? QStringLiteral("devices/virtual/block/")
                                         : QStringLiteral("devices/pci-fixture/controller/block/");
        const QString target = QDir(root.path()).filePath(base + name);
        if (!QDir().mkpath(target)) return false;
        if (backingDevice && !QDir().mkpath(QDir(target).filePath(QStringLiteral("device")))) return false;
        if (!writeFile(QDir(target).filePath(QStringLiteral("dev")), QByteArray::number(major) + ':' + QByteArray::number(minor) + '\n')) return false;
        if (!diskseq.isEmpty() && !writeFile(QDir(target).filePath(QStringLiteral("diskseq")), diskseq + '\n')) return false;
        if (partition && !writeFile(QDir(target).filePath(QStringLiteral("partition")), "1\n")) return false;
        return QFile::link(target, link(name));
    }
    QString link(const QString &name) const { return QDir(sys).filePath(name); }
    QString target(const QString &name) const { return QFileInfo(link(name)).canonicalFilePath(); }
    bool counters(const QByteArray &value) { return writeFile(stats, value); }
    QTemporaryDir root;
    QString sys, stats;
};
DiskActivitySnapshot snapshot(quint64 sequence = 1)
{
    DiskActivitySnapshot value; value.sequence = sequence; value.collectedAtUtc = QDateTime::currentDateTimeUtc(); value.sampleWindowMs = 1000;
    value.summary = QStringLiteral("Fixture disk activity");
    value.readings = {{QStringLiteral("disk-a"), QStringLiteral("Fixture disk A"), true, 25, QStringLiteral("Fixture busy-time interval")},
                      {QStringLiteral("disk-b"), QStringLiteral("Fixture disk B"), true, 75, QStringLiteral("Fixture busy-time interval")}};
    return value;
}
QVariant role(const DiskActivityModel &model, int row, int name) { return model.data(model.index(row, 0), name); }
bool percentage(double actual, double expected) { return std::isfinite(actual) && std::abs(actual - expected) <= 0.000001; }
DiskActivitySnapshot last(const QSignalSpy &spy) { return qvariant_cast<DiskActivitySnapshot>(spy.last().at(0)); }
struct Actor final {
    QThread thread;
    QPointer<LinuxDiskActivityProvider> provider;
    void stop()
    {
        if (thread.isRunning()) {
            if (provider) QMetaObject::invokeMethod(provider, "stop", Qt::BlockingQueuedConnection);
            thread.quit(); thread.wait();
        }
    }
    ~Actor() { stop(); }
};
}

class DiskActivityTest final : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { qRegisterMetaType<DiskActivitySnapshot>(); }
    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }

    void diskstatsParsesBusyTimeAndFutureNumericFields()
    {
        const auto legacy = LinuxDiskActivityProvider::parseDiskstats(diskLine("sda", 8, 0, 1000, 987654321));
        QVERIFY2(legacy.error.isEmpty(), qPrintable(legacy.error)); QCOMPARE(legacy.devices.size(), 1);
        const auto counter = legacy.devices.value(QStringLiteral("8:0"));
        QCOMPARE(counter.deviceName, QStringLiteral("sda")); QCOMPARE(counter.major, quint32(8)); QCOMPARE(counter.minor, quint32(0)); QCOMPARE(counter.busyMs, quint64(1000));
        QByteArray modern = diskLine("nvme0n1", 259, 0, 1250); modern.chop(1); modern += " 1 2 3 4 5 6\n";
        const auto parsed = LinuxDiskActivityProvider::parseDiskstats(modern);
        QVERIFY2(parsed.error.isEmpty(), qPrintable(parsed.error)); QCOMPARE(parsed.devices.value(QStringLiteral("259:0")).busyMs, quint64(1250));
        const auto maximum = LinuxDiskActivityProvider::parseDiskstats(diskLine("sda", 8, 0, std::numeric_limits<quint64>::max()));
        QVERIFY2(maximum.error.isEmpty(), qPrintable(maximum.error)); QCOMPARE(maximum.devices.value(QStringLiteral("8:0")).busyMs, std::numeric_limits<quint64>::max());
        // A temporarily empty kernel inventory is not a measured zero. The
        // provider must find matching counters before a reading is available.
        QVERIFY(LinuxDiskActivityProvider::parseDiskstats({}).devices.isEmpty());
    }
    void malformedDiskstats_data()
    {
        QTest::addColumn<QByteArray>("data");
        QTest::newRow("short") << QByteArray("8 0 sda 1 2 3\n");
        QTest::newRow("negative-busy") << QByteArray("8 0 sda 1 2 3 4 5 6 7 8 9 -1 11\n");
        QTest::newRow("invalid-busy") << QByteArray("8 0 sda 1 2 3 4 5 6 7 8 9 nope 11\n");
        QTest::newRow("unsigned-overflow") << QByteArray("8 0 sda 1 2 3 4 5 6 7 8 9 18446744073709551616 11\n");
        QTest::newRow("major-overflow") << QByteArray("4294967296 0 sda 1 2 3 4 5 6 7 8 9 10 11\n");
        QTest::newRow("minor-negative") << QByteArray("8 -1 sda 1 2 3 4 5 6 7 8 9 10 11\n");
        QTest::newRow("invalid-weighted") << QByteArray("8 0 sda 1 2 3 4 5 6 7 8 9 10 invalid\n");
        QTest::newRow("invalid-future-field") << QByteArray("8 0 sda 1 2 3 4 5 6 7 8 9 10 11 invalid\n");
        QTest::newRow("duplicate-device-number") << diskLine("sda", 8, 0, 10) + diskLine("different", 8, 0, 20);
        QTest::newRow("bounded-input") << QByteArray(int(LinuxDiskActivityProvider::maximumRead + 1), 'x');
    }
    void malformedDiskstats()
    {
        QFETCH(QByteArray, data);
        QVERIFY(!LinuxDiskActivityProvider::parseDiskstats(data).error.isEmpty());
    }
    void inventoryUsesWholeBackedDevicesAndStableDiskSequence()
    {
        Fixture fixture; QVERIFY(fixture.root.isValid());
        QVERIFY(fixture.add("sda", 8, 0)); QVERIFY(fixture.add("nvme0n1", 259, 0)); QVERIFY(fixture.add("vda", 252, 0));
        QVERIFY(fixture.add("sda1", 8, 1, true));
        QVERIFY(fixture.add("loop0", 7, 0)); QVERIFY(fixture.add("ram0", 1, 0));
        QVERIFY(fixture.add("dm-0", 253, 0)); QVERIFY(fixture.add("md0", 9, 0));
        QVERIFY(fixture.add("virtual-disk", 251, 0, false, true, true));
        QVERIFY(fixture.add("unbacked", 8, 32, false, false));
        QVERIFY(fixture.add("nvme2n1", 259, 2));
        QVERIFY(writeFile(QDir(fixture.target("nvme2n1")).filePath(QStringLiteral("hidden")), "1\n"));
        QVERIFY(QFile::link(fixture.target("sda"), fixture.link("sda-alias")));
        auto inventory = LinuxDiskActivityProvider::discover(fixture.sys);
        QVERIFY2(inventory.error.isEmpty(), qPrintable(inventory.error)); QVERIFY(!inventory.truncated);
        QStringList names; QSet<QString> identities; QString original;
        for (const auto &device : inventory.devices) {
            names.append(device.deviceName); identities.insert(device.itemKey); QVERIFY(!device.displayName.isEmpty());
            if (device.deviceName == "sda") original = device.itemKey;
        }
        names.sort(); QCOMPARE(names, QStringList({"nvme0n1", "sda", "vda"})); QCOMPARE(identities.size(), 3);
        QVERIFY(writeFile(QDir(fixture.target("sda")).filePath(QStringLiteral("diskseq")), "2\n"));
        inventory = LinuxDiskActivityProvider::discover(fixture.sys);
        QString replacement; for (const auto &device : inventory.devices) if (device.deviceName == "sda") replacement = device.itemKey;
        QVERIFY(!original.isEmpty() && !replacement.isEmpty()); QVERIFY(original != replacement);
    }
    void inventoryBoundsAndMalformedMetadataAreExplicitlyUnavailable()
    {
        Fixture fixture; QVERIFY(fixture.root.isValid());
        for (int i = 0; i <= LinuxDiskActivityProvider::maximumReadings; ++i)
            QVERIFY(fixture.add(QStringLiteral("fixture%1").arg(i), 8, quint32(i)));
        const auto limited = LinuxDiskActivityProvider::discover(fixture.sys);
        QCOMPARE(limited.devices.size(), LinuxDiskActivityProvider::maximumReadings); QVERIFY(limited.truncated);

        Fixture malformed; QVERIFY(malformed.add("sda", 8, 0));
        QVERIFY(writeFile(QDir(malformed.target("sda")).filePath(QStringLiteral("dev")), "8:not-a-number\n"));
        auto inventory = LinuxDiskActivityProvider::discover(malformed.sys);
        QVERIFY(inventory.devices.isEmpty()); QVERIFY(!inventory.error.isEmpty());
        QVERIFY(writeFile(QDir(malformed.target("sda")).filePath(QStringLiteral("dev")), "8:0\n"));
        QVERIFY(writeFile(QDir(malformed.target("sda")).filePath(QStringLiteral("hidden")), "invalid\n"));
        inventory = LinuxDiskActivityProvider::discover(malformed.sys);
        QVERIFY(inventory.devices.isEmpty()); QVERIFY(!inventory.error.isEmpty());
    }
    void calculateUsesMonotonicBusyDeltaAndRejectsBaselinesOrResets()
    {
        DiskActivityDevice device; device.itemKey = "disk"; device.deviceName = device.displayName = "sda"; device.major = 8;
        DiskActivityCounter before{"sda", 8, 0, 1000}, after{"sda", 8, 0, 1250};
        auto value = LinuxDiskActivityProvider::calculate(device, &before, &after, 1000);
        QVERIFY2(value.available, qPrintable(value.detail)); QVERIFY(percentage(value.percentage, 25)); QCOMPARE(value.itemKey, device.itemKey);
        value = LinuxDiskActivityProvider::calculate(device, &before, &before, 1000); QVERIFY(value.available); QVERIFY(percentage(value.percentage, 0));
        after.busyMs = 2000; value = LinuxDiskActivityProvider::calculate(device, &before, &after, 1000); QVERIFY(value.available); QVERIFY(percentage(value.percentage, 100));
        after.busyMs = 2250; value = LinuxDiskActivityProvider::calculate(device, &before, &after, 1000); QVERIFY(value.available); QVERIFY(percentage(value.percentage, 100)); QVERIFY(!value.detail.isEmpty());
        QVERIFY(!LinuxDiskActivityProvider::calculate(device, nullptr, &after, 1000).available);
        QVERIFY(!LinuxDiskActivityProvider::calculate(device, &before, nullptr, 1000).available);
        QVERIFY(!LinuxDiskActivityProvider::calculate(device, &before, &after, 0).available);
        QVERIFY(!LinuxDiskActivityProvider::calculate(device, &before, &after, -1).available);
        QVERIFY(!LinuxDiskActivityProvider::calculate(device, &before, &after, LinuxDiskActivityProvider::maximumSampleGapMs + 1).available);
        after.busyMs = 999; QVERIFY(!LinuxDiskActivityProvider::calculate(device, &before, &after, 1000).available);
        before.busyMs = std::numeric_limits<quint64>::max() - 250; after.busyMs = std::numeric_limits<quint64>::max();
        value = LinuxDiskActivityProvider::calculate(device, &before, &after, 1000); QVERIFY(value.available); QVERIFY(percentage(value.percentage, 25));
    }
    void providerRecoversAfterMissingOrMalformedCountersWithFreshBaseline()
    {
        Fixture fixture; QVERIFY(fixture.root.isValid()); QVERIFY(fixture.add("sda", 8, 0)); QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1000)));
        qint64 clock = 1000; LinuxDiskActivityProvider provider(fixture.sys, fixture.stats, 10000, nullptr, [&] { return clock; });
        QSignalSpy emitted(&provider, &LinuxDiskActivityProvider::snapshotReady); provider.start(); QCOMPARE(emitted.size(), 1);
        auto value = last(emitted); QCOMPARE(value.readings.size(), 1); QVERIFY(!value.readings[0].available); QVERIFY(value.collectedAtUtc.isValid());
        clock += 1000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1250))); provider.sampleNow();
        value = last(emitted); QCOMPARE(value.sampleWindowMs, qint64(1000)); QVERIFY(value.readings[0].available); QVERIFY(percentage(value.readings[0].percentage, 25));
        const quint64 sequence = value.sequence; provider.start(); QCOMPARE(last(emitted).sequence, sequence);
        clock += 1000; QVERIFY(QFile::remove(fixture.stats)); provider.sampleNow(); value = last(emitted); QVERIFY(!value.error.isEmpty()); QVERIFY(!value.readings[0].available);
        clock += 1000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1500))); provider.sampleNow(); QVERIFY(!last(emitted).readings[0].available);
        clock += 1000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1750))); provider.sampleNow(); QVERIFY(last(emitted).readings[0].available);
        clock += 1000; QVERIFY(fixture.counters("malformed\n")); provider.sampleNow(); QVERIFY(!last(emitted).readings[0].available);
        clock += 1000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 2000))); provider.sampleNow(); QVERIFY(!last(emitted).readings[0].available);
        clock += 1000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 2250))); provider.sampleNow(); QVERIFY(last(emitted).readings[0].available);
        provider.stop(); const int count = emitted.size(); provider.sampleNow(); QCOMPARE(emitted.size(), count);
        clock += 1000; provider.start(); QVERIFY(!last(emitted).readings[0].available); provider.stop();
    }
    void providerResetsCounterAndHotplugBaselinesAndLimitsClockGaps()
    {
        Fixture fixture; QVERIFY(fixture.add("sda", 8, 0)); QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1000)));
        qint64 clock = 1000; LinuxDiskActivityProvider provider(fixture.sys, fixture.stats, 10000, nullptr, [&] { return clock; });
        QSignalSpy emitted(&provider, &LinuxDiskActivityProvider::snapshotReady); provider.start(); const QString oldKey = last(emitted).readings[0].itemKey;
        clock = 2000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 100))); provider.sampleNow(); QVERIFY(!last(emitted).readings[0].available);
        clock = 3000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 350))); provider.sampleNow(); QVERIFY(percentage(last(emitted).readings[0].percentage, 25));
        QVERIFY(writeFile(QDir(fixture.target("sda")).filePath(QStringLiteral("diskseq")), "2\n"));
        clock = 4000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 600))); provider.sampleNow(); QVERIFY(!last(emitted).readings[0].available); QVERIFY(last(emitted).readings[0].itemKey != oldKey);
        clock = 5000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 850))); provider.sampleNow(); QVERIFY(last(emitted).readings[0].available);
        clock = 11000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1100))); provider.sampleNow(); QVERIFY(!last(emitted).readings[0].available);
        clock = 12000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1350))); provider.sampleNow(); QVERIFY(last(emitted).readings[0].available);
        clock = 11500; provider.sampleNow(); QVERIFY(!last(emitted).readings[0].available);
        clock = 12500; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1600))); provider.sampleNow(); QVERIFY(last(emitted).readings[0].available);
        QVERIFY(QFile::remove(fixture.link("sda"))); clock = 13500; provider.sampleNow(); QVERIFY(last(emitted).readings.isEmpty());
        QVERIFY(fixture.add("sda", 8, 0, false, true, false, "3")); clock = 14500; provider.sampleNow(); QVERIFY(!last(emitted).readings[0].available);
        provider.stop();
    }
    void missingDeviceCounterNeedsItsOwnFreshPair()
    {
        Fixture fixture; QVERIFY(fixture.add("sda", 8, 0)); QVERIFY(fixture.add("sdb", 8, 16));
        QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1000)));
        qint64 clock = 1000; LinuxDiskActivityProvider provider(fixture.sys, fixture.stats, 10000, nullptr, [&] { return clock; });
        QSignalSpy emitted(&provider, &LinuxDiskActivityProvider::snapshotReady); provider.start();
        clock += 1000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1250))); provider.sampleNow();
        auto value = last(emitted); QCOMPARE(value.readings.size(), 2);
        QVERIFY(value.readings[0].available); QVERIFY(percentage(value.readings[0].percentage, 25)); QVERIFY(!value.readings[1].available);
        clock += 1000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1500) + diskLine("sdb", 8, 16, 100))); provider.sampleNow();
        value = last(emitted); QVERIFY(value.readings[0].available); QVERIFY(!value.readings[1].available);
        clock += 1000; QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1750) + diskLine("sdb", 8, 16, 350))); provider.sampleNow();
        value = last(emitted); QVERIFY(value.readings[0].available); QVERIFY(value.readings[1].available);
        QVERIFY(percentage(value.readings[1].percentage, 25)); provider.stop();
    }
    void absentInventoryAndNoEligibleDeviceNeverBecomeMeasuredZero()
    {
        Fixture fixture; QVERIFY(fixture.counters(diskLine("loop0", 7, 0, 500)));
        QVERIFY(fixture.add("loop0", 7, 0));
        LinuxDiskActivityProvider provider(fixture.sys, fixture.stats, 10000); QSignalSpy emitted(&provider, &LinuxDiskActivityProvider::snapshotReady);
        provider.start(); auto value = last(emitted); QVERIFY(value.readings.isEmpty()); QVERIFY(!value.error.isEmpty() || !value.summary.isEmpty()); provider.stop();
        const auto absent = LinuxDiskActivityProvider::discover(QDir(fixture.root.path()).filePath(QStringLiteral("missing-class")));
        QVERIFY(absent.devices.isEmpty()); QVERIFY(!absent.error.isEmpty());
    }
    void modelUsesBusiestOnlyWhenEveryCurrentDeviceIsValid()
    {
        DiskActivityModel model; QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        auto value = snapshot(); model.applySnapshot(value);
        QCOMPARE(model.count(), 2); QVERIFY(model.aggregateAvailable()); QVERIFY(model.aggregatePercentage().isValid()); QVERIFY(percentage(model.aggregatePercentage().toDouble(), 75));
        QVERIFY(role(model, 0, DiskActivityModel::AvailableRole).toBool()); QVERIFY(role(model, 0, DiskActivityModel::ObservedAtRole).toDateTime().isValid());
        ++value.sequence; value.readings[1].available = false; value.readings[1].detail = QStringLiteral("Collecting baseline"); model.applySnapshot(value);
        QVERIFY(!model.aggregateAvailable()); QVERIFY(!model.aggregatePercentage().isValid()); QVERIFY(!model.aggregateDetail().isEmpty());
        QVERIFY(role(model, 0, DiskActivityModel::AvailableRole).toBool()); QVERIFY(!role(model, 1, DiskActivityModel::PercentageRole).isValid());
        ++value.sequence; value.readings[1].available = true; value.error = QStringLiteral("Incomplete fixture collection"); model.applySnapshot(value); QVERIFY(!model.aggregateAvailable());
        ++value.sequence; value.error.clear(); value.truncated = true; model.applySnapshot(value); QVERIFY(!model.aggregateAvailable());
        ++value.sequence; value.truncated = false; model.applySnapshot(value); QVERIFY(model.aggregateAvailable()); QVERIFY(percentage(model.aggregatePercentage().toDouble(), 75));
    }
    void invalidModelReadings_data()
    {
        QTest::addColumn<double>("reading"); QTest::addColumn<qint64>("window");
        QTest::newRow("negative") << -1.0 << qint64(1000);
        QTest::newRow("above100") << 100.1 << qint64(1000);
        QTest::newRow("nan") << std::numeric_limits<double>::quiet_NaN() << qint64(1000);
        QTest::newRow("infinity") << std::numeric_limits<double>::infinity() << qint64(1000);
        QTest::newRow("baseline") << 25.0 << qint64(0);
        QTest::newRow("backward") << 25.0 << qint64(-1);
        QTest::newRow("oversized-gap") << 25.0 << qint64(5001);
    }
    void invalidModelReadings()
    {
        QFETCH(double, reading); QFETCH(qint64, window); DiskActivityModel model; auto value = snapshot();
        value.readings.resize(1); value.readings[0].percentage = reading; value.sampleWindowMs = window; model.applySnapshot(value);
        QCOMPARE(model.rowCount(), 1); QVERIFY(!role(model, 0, DiskActivityModel::AvailableRole).toBool());
        QVERIFY(!role(model, 0, DiskActivityModel::PercentageRole).isValid()); QVERIFY(!role(model, 0, DiskActivityModel::ObservedAtRole).isValid());
        QVERIFY(!model.aggregateAvailable()); QVERIFY(!model.aggregatePercentage().isValid());
    }
    void modelPreservesIdentityAcrossUpdatesAndInvalidatesStaleStoppedValues()
    {
        DiskActivityModel model; QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset); auto value = snapshot(); model.applySnapshot(value);
        QPersistentModelIndex a = model.index(0, 0), b = model.index(1, 0);
        ++value.sequence; value.readings[0].percentage = 50; value.readings.move(1, 0); model.applySnapshot(value);
        QVERIFY(a.isValid() && b.isValid()); QCOMPARE(model.data(a, DiskActivityModel::ItemKeyRole).toString(), QStringLiteral("disk-a"));
        QVERIFY(percentage(model.data(a, DiskActivityModel::PercentageRole).toDouble(), 50)); QCOMPARE(resets.size(), 0);
        model.checkStale(value.collectedAtUtc.addMSecs(DiskActivityModel::staleAfterMs + 1)); QVERIFY(model.stale()); QVERIFY(!model.aggregateAvailable());
        QVERIFY(a.isValid()); QVERIFY(!model.data(a, DiskActivityModel::PercentageRole).isValid()); QVERIFY(!model.data(a, DiskActivityModel::ObservedAtRole).isValid());
        ++value.sequence; value.collectedAtUtc = QDateTime::currentDateTimeUtc(); model.applySnapshot(value); QVERIFY(!model.stale()); QVERIFY(model.aggregateAvailable());
        model.markStopped(); QVERIFY(a.isValid() && b.isValid()); QVERIFY(!model.aggregateAvailable());
        model.reset(); QVERIFY(a.isValid() && b.isValid()); QCOMPARE(resets.size(), 0); QVERIFY(!model.aggregateAvailable());
        value.sequence = 1; value.collectedAtUtc = QDateTime::currentDateTimeUtc(); value.readings.resize(1); model.applySnapshot(value);
        QCOMPARE(model.count(), 1); QVERIFY(b.isValid()); QVERIFY(!a.isValid());
    }
    void invalidTimestampsAreIgnoredAndInvalidInventoriesRetainOnlyIdentities()
    {
        DiskActivityModel model; auto value = snapshot(); model.applySnapshot(value); const auto initial = model.aggregatePercentage();
        value.readings[0].percentage = 90; model.applySnapshot(value); QCOMPARE(model.aggregatePercentage(), initial);
        ++value.sequence; value.collectedAtUtc = {}; model.applySnapshot(value); QCOMPARE(model.aggregatePercentage(), initial);
        value.collectedAtUtc = QDateTime::currentDateTimeUtc().addMSecs(-DiskActivityModel::staleAfterMs - 1); model.applySnapshot(value); QCOMPARE(model.aggregatePercentage(), initial);
        value.collectedAtUtc = QDateTime::currentDateTimeUtc().addMSecs(2000); model.applySnapshot(value); QCOMPARE(model.aggregatePercentage(), initial);
        value.collectedAtUtc = QDateTime::currentDateTimeUtc(); value.readings.append(value.readings[0]); model.applySnapshot(value); QCOMPARE(model.count(), 2);
        QVERIFY(!model.aggregateAvailable()); QVERIFY(!model.aggregatePercentage().isValid());
        QCOMPARE(role(model, 0, DiskActivityModel::ItemKeyRole).toString(), QStringLiteral("disk-a"));
        QCOMPARE(role(model, 1, DiskActivityModel::ItemKeyRole).toString(), QStringLiteral("disk-b"));
        value.readings.clear(); for (int i = 0; i <= LinuxDiskActivityProvider::maximumReadings; ++i) value.readings.append({QStringLiteral("disk-%1").arg(i),QStringLiteral("Fixture"),true,10,QStringLiteral("Fixture")});
        ++value.sequence; model.applySnapshot(value); QCOMPARE(model.count(), 2); QVERIFY(!model.aggregateAvailable());
        QVERIFY(!role(model, 0, DiskActivityModel::PercentageRole).isValid());
    }
    void providerRunsItsClockAndTimerOnWorkerAndStopsCleanly()
    {
        Fixture fixture; QVERIFY(fixture.add("sda", 8, 0)); QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1000)));
        std::atomic<qint64> clock{1000}; std::atomic<bool> wrongThread{false}; Actor actor;
        actor.provider = new LinuxDiskActivityProvider(fixture.sys, fixture.stats, 30, nullptr, [&] {
            if (QThread::currentThread() != &actor.thread) wrongThread.store(true);
            return clock.fetch_add(1000);
        });
        actor.provider->moveToThread(&actor.thread);
        connect(&actor.thread, &QThread::started, actor.provider, &LinuxDiskActivityProvider::start);
        connect(&actor.thread, &QThread::finished, actor.provider, &QObject::deleteLater);
        QObject receiver; QVector<DiskActivitySnapshot> seen;
        connect(actor.provider, &LinuxDiskActivityProvider::snapshotReady, &receiver, [&](const auto &value) { seen.append(value); }, Qt::QueuedConnection);
        actor.thread.start(); QTRY_VERIFY_WITH_TIMEOUT(seen.size() >= 2, 1500);
        QVERIFY(!wrongThread.load()); QCOMPARE(seen[0].readings.size(), 1); QCOMPARE(seen[1].readings.size(), 1);
        QVERIFY(!seen[0].readings[0].available); QVERIFY(seen[1].readings[0].available); QVERIFY(percentage(seen[1].readings[0].percentage, 0));
        for (int i = 1; i < seen.size(); ++i) QVERIFY(seen[i].sequence > seen[i - 1].sequence);
        actor.stop(); QCoreApplication::processEvents(); const int count = seen.size(); QTest::qWait(80); QCOMPARE(seen.size(), count); QVERIFY(actor.provider.isNull());
    }
    void monitorStartStopRestartKeepsTheModelOnItsOwningThread()
    {
        Fixture fixture; QVERIFY(fixture.add("sda", 8, 0)); QVERIFY(fixture.counters(diskLine("sda", 8, 0, 1000)));
        DiskActivityModel model; std::atomic<bool> wrongThread{false}; QThread *owner = model.thread();
        DiskActivityMonitor monitor(&model, fixture.sys, fixture.stats, 30);
        connect(&model, &DiskActivityModel::stateChanged, &model, [&wrongThread, owner] {
            if (QThread::currentThread() != owner) wrongThread.store(true);
        }, Qt::DirectConnection);
        monitor.start(); monitor.start(); QVERIFY(monitor.isRunning());
        QTRY_VERIFY_WITH_TIMEOUT(model.aggregateAvailable(), 1500); QVERIFY(percentage(model.aggregatePercentage().toDouble(), 0));
        QCOMPARE(model.thread(), QCoreApplication::instance()->thread()); QPersistentModelIndex row = model.index(0, 0);
        QElapsedTimer elapsed; elapsed.start(); monitor.stop(); QVERIFY(elapsed.elapsed() < 1500); QVERIFY(!monitor.isRunning());
        QVERIFY(row.isValid()); QVERIFY(!model.aggregateAvailable()); QVERIFY(!model.aggregatePercentage().isValid());
        monitor.start(); QTRY_VERIFY_WITH_TIMEOUT(model.aggregateAvailable(), 1500); QVERIFY(row.isValid());
        monitor.stop(); QTest::qWait(80); QVERIFY(!model.aggregateAvailable()); QVERIFY(!wrongThread.load());
    }
};

QTEST_MAIN(DiskActivityTest)
#include "disk_activity.moc"
