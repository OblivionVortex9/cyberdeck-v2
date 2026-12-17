#include "HardwareModel.h"
#include "HardwareMonitor.h"
#include "LinuxSystemProvider.h"
#include "SystemSnapshot.h"

#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPersistentModelIndex>
#include <QSaveFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>
#include <QThread>
#include <QTimer>

#include <cmath>
#include <limits>

namespace {
const QByteArray firstStat("cpu 1000 0 500 5000 100 50 50 0 100 10\n"
                           "cpu0 20 0 20 100 0 0 0 0 0 0\n");
const QByteArray nextStat("cpu 1100 0 550 5100 100 50 50 0 200 50\n");
const QByteArray firstMemory("MemFree: 100000 kB\nMemAvailable: 2000000 kB\n"
                             "Buffers: 123 kB\nMemTotal: 8000000 kB\n");

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

bool writeProc(const QString &directory, const QByteArray &stat = firstStat,
               const QByteArray &memory = firstMemory)
{
    return writeFile(QDir(directory).filePath(QStringLiteral("stat")), stat)
        && writeFile(QDir(directory).filePath(QStringLiteral("meminfo")), memory);
}

SystemSnapshot snapshot(quint64 sequence = 1, double cpu = 25.0, double memory = 75.0)
{
    SystemSnapshot value;
    value.sequence = sequence;
    value.collectedAtUtc = QDateTime::currentDateTimeUtc();
    value.cpu.available = true;
    value.cpu.percentage = cpu;
    value.memory.available = true;
    value.memory.percentage = memory;
    value.memoryTotalBytes = 8000000ULL * 1024;
    value.memoryAvailableBytes = 2000000ULL * 1024;
    return value;
}

bool samePercentage(double value, double expected)
{
    return std::isfinite(value) && std::abs(value - expected) <= .000001;
}

QVariant role(const HardwareModel &model, int row, int roleName)
{
    return model.data(model.index(row, 0), roleName);
}
} // namespace

class HardwareTest final : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        qRegisterMetaType<SystemSnapshot>();
    }

    void init()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral(".*")));
    }

    void cpuParsingUsesAggregateAndAvoidsGuestDoubleCounting()
    {
        const auto before = LinuxProc::parseCpuStat(firstStat);
        const auto after = LinuxProc::parseCpuStat(nextStat);
        QVERIFY2(before.valid, qPrintable(before.error));
        QVERIFY2(after.valid, qPrintable(after.error));
        QCOMPARE(before.total, quint64(6700));
        QCOMPARE(before.idle, quint64(5100));
        QCOMPARE(after.total, quint64(6950));
        QCOMPARE(after.idle, quint64(5200));
        const auto usage = LinuxProc::cpuUsage(before, after);
        QVERIFY2(usage.available, qPrintable(usage.error));
        QVERIFY(samePercentage(usage.percentage, 60.0));
        QVERIFY(usage.error.isEmpty());

        const auto minimum = LinuxProc::parseCpuStat("\n cpu 2 3 5 10\n");
        QVERIFY2(minimum.valid, qPrintable(minimum.error));
        QCOMPARE(minimum.total, quint64(20));
        QCOMPARE(minimum.idle, quint64(10));
    }

    void invalidCpuStat_data()
    {
        QTest::addColumn<QByteArray>("contents");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("per-core-only") << QByteArray("cpu0 1 2 3 4\n");
        QTest::newRow("short") << QByteArray("cpu 1 2 3\n");
        QTest::newRow("negative") << QByteArray("cpu -1 2 3 4\n");
        QTest::newRow("nonnumeric") << QByteArray("cpu 1 2 nope 4\n");
        QTest::newRow("number-overflow") << QByteArray("cpu 18446744073709551616 2 3 4\n");
        QTest::newRow("sum-overflow") << QByteArray("cpu 18446744073709551615 2 3 4\n");
        QTest::newRow("unknown-counter-format") << QByteArray("cpu 1 2 3 4 5 6 7 8 9 10 11\n");
    }

    void invalidCpuStat()
    {
        QFETCH(QByteArray, contents);
        const auto parsed = LinuxProc::parseCpuStat(contents);
        QVERIFY(!parsed.valid);
        QVERIFY(!parsed.error.isEmpty());
    }

    void cpuDeltasRejectWarmupResetAndZeroElapsedCounters()
    {
        const auto before = LinuxProc::parseCpuStat(firstStat);
        const auto after = LinuxProc::parseCpuStat(nextStat);
        QVERIFY(!LinuxProc::cpuUsage({}, before).available);
        QVERIFY(!LinuxProc::cpuUsage(before, before).available);
        QVERIFY(!LinuxProc::cpuUsage(after, before).available);
        // An iowait decrease can be masked by a larger increase elsewhere.
        const auto regressed = LinuxProc::parseCpuStat("cpu 1500 0 550 5100 99 50 50 0 200 50\n");
        QVERIFY(regressed.valid && regressed.total > after.total);
        QVERIFY(!LinuxProc::cpuUsage(after, regressed).available);
        const auto changedFields = LinuxProc::parseCpuStat("cpu 1200 0 600 5200\n");
        QVERIFY(changedFields.valid);
        QVERIFY(!LinuxProc::cpuUsage(after, changedFields).available);

        const auto idleBefore = LinuxProc::parseCpuStat("cpu 1 0 0 10\n");
        const auto idleAfter = LinuxProc::parseCpuStat("cpu 1 0 0 20\n");
        const auto busyAfter = LinuxProc::parseCpuStat("cpu 11 0 0 10\n");
        QVERIFY(samePercentage(LinuxProc::cpuUsage(idleBefore, idleAfter).percentage, 0.0));
        QVERIFY(LinuxProc::cpuUsage(idleBefore, idleAfter).available);
        QVERIFY(samePercentage(LinuxProc::cpuUsage(idleBefore, busyAfter).percentage, 100.0));
        QVERIFY(LinuxProc::cpuUsage(idleBefore, busyAfter).available);
    }

    void memoryUsesAvailableRatherThanFree()
    {
        const auto parsed = LinuxProc::parseMemoryInfo(firstMemory);
        QVERIFY2(parsed.reading.available, qPrintable(parsed.reading.error));
        QVERIFY(samePercentage(parsed.reading.percentage, 75.0));
        QCOMPARE(parsed.totalBytes, quint64(8000000ULL * 1024));
        QCOMPARE(parsed.availableBytes, quint64(2000000ULL * 1024));
        const auto allAvailable = LinuxProc::parseMemoryInfo("MemTotal: 100 kB\nMemAvailable: 100 kB\n");
        QVERIFY(allAvailable.reading.available);
        QVERIFY(samePercentage(allAvailable.reading.percentage, 0.0));
        const auto noneAvailable = LinuxProc::parseMemoryInfo("MemTotal: 100 kB\nMemAvailable: 0 kB\n");
        QVERIFY(noneAvailable.reading.available);
        QVERIFY(samePercentage(noneAvailable.reading.percentage, 100.0));
    }

    void invalidMemoryInfo_data()
    {
        QTest::addColumn<QByteArray>("contents");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("missing-available") << QByteArray("MemTotal: 100 kB\nMemFree: 50 kB\n");
        QTest::newRow("missing-total") << QByteArray("MemAvailable: 50 kB\n");
        QTest::newRow("zero-total") << QByteArray("MemTotal: 0 kB\nMemAvailable: 0 kB\n");
        QTest::newRow("available-exceeds-total") << QByteArray("MemTotal: 100 kB\nMemAvailable: 101 kB\n");
        QTest::newRow("wrong-unit") << QByteArray("MemTotal: 100 MB\nMemAvailable: 50 kB\n");
        QTest::newRow("negative") << QByteArray("MemTotal: 100 kB\nMemAvailable: -1 kB\n");
        QTest::newRow("malformed") << QByteArray("MemTotal: nope kB\nMemAvailable: 50 kB\n");
        QTest::newRow("byte-overflow") << QByteArray("MemTotal: 18446744073709551615 kB\nMemAvailable: 50 kB\n");
        QTest::newRow("duplicate") << QByteArray("MemTotal: 100 kB\nMemTotal: 200 kB\nMemAvailable: 50 kB\n");
    }

    void invalidMemoryInfo()
    {
        QFETCH(QByteArray, contents);
        const auto parsed = LinuxProc::parseMemoryInfo(contents);
        QVERIFY(!parsed.reading.available);
        QVERIFY(!parsed.reading.error.isEmpty());
    }

    void injectedProviderTracksIndependentAvailabilityAndResetsCpuBaseline()
    {
        QTemporaryDir proc;
        QVERIFY(proc.isValid());
        QVERIFY(writeProc(proc.path()));
        LinuxSystemProvider provider(proc.path());
        QSignalSpy emitted(&provider, &LinuxSystemProvider::snapshotReady);
        QVERIFY(emitted.isValid());
        provider.sampleNow();
        QCOMPARE(emitted.count(), 1);
        auto first = qvariant_cast<SystemSnapshot>(emitted.last().at(0));
        QVERIFY(first.collectedAtUtc.isValid());
        QVERIFY(first.sequence > 0);
        QVERIFY(!first.cpu.available);
        QVERIFY(!first.cpu.error.isEmpty());
        QVERIFY(first.memory.available);
        QVERIFY(writeProc(proc.path(), nextStat));
        provider.sampleNow();
        auto next = qvariant_cast<SystemSnapshot>(emitted.last().at(0));
        QCOMPARE(next.sequence, first.sequence + 1);
        QVERIFY(next.cpu.available && next.memory.available);
        QVERIFY(samePercentage(next.cpu.percentage, 60.0));
        QVERIFY(QFile::remove(QDir(proc.path()).filePath(QStringLiteral("stat"))));
        provider.sampleNow();
        auto missing = qvariant_cast<SystemSnapshot>(emitted.last().at(0));
        QVERIFY(!missing.cpu.available && missing.memory.available);
        QVERIFY(!missing.cpu.error.isEmpty());
        QVERIFY(writeFile(QDir(proc.path()).filePath(QStringLiteral("stat")), nextStat));
        provider.sampleNow();
        auto restored = qvariant_cast<SystemSnapshot>(emitted.last().at(0));
        QVERIFY(!restored.cpu.available && restored.memory.available);
        QVERIFY(writeFile(QDir(proc.path()).filePath(QStringLiteral("meminfo")), "MemFree: 100 kB\n"));
        provider.sampleNow();
        const auto badMemory = qvariant_cast<SystemSnapshot>(emitted.last().at(0));
        QVERIFY(!badMemory.memory.available);
        QCOMPARE(badMemory.memoryTotalBytes, quint64(0));
        QCOMPARE(badMemory.memoryAvailableBytes, quint64(0));
    }

    void providerReadsBoundedAggregateWithoutLimitingCpuCount()
    {
        QTemporaryDir proc;
        QVERIFY(proc.isValid());
        QByteArray manyCpus = firstStat;
        for (int index = 0; index < 10000; ++index) {
            manyCpus += "cpu" + QByteArray::number(index) + " 1 2 3 4 5 6 7 8 0 0\n";
        }
        QVERIFY(writeProc(proc.path(), manyCpus));
        LinuxSystemProvider provider(proc.path());
        QSignalSpy emitted(&provider, &LinuxSystemProvider::snapshotReady);
        provider.sampleNow();
        QVERIFY(writeFile(QDir(proc.path()).filePath(QStringLiteral("stat")), nextStat));
        provider.sampleNow();
        const auto normal = qvariant_cast<SystemSnapshot>(emitted.last().at(0));
        QVERIFY(normal.cpu.available && normal.memory.available);
        // A numeric prefix followed by padding must not become a valid line
        // merely because a bounded read silently truncated the padding.
        QVERIFY(writeFile(QDir(proc.path()).filePath(QStringLiteral("stat")), "cpu 1 2 3 4" + QByteArray(5000, ' ') + "\n"));
        QVERIFY(writeFile(QDir(proc.path()).filePath(QStringLiteral("meminfo")), firstMemory + QByteArray(70000, 'x')));
        provider.sampleNow();
        const auto oversized = qvariant_cast<SystemSnapshot>(emitted.last().at(0));
        QVERIFY(!oversized.cpu.available && !oversized.memory.available);
        QVERIFY(!oversized.cpu.error.isEmpty() && !oversized.memory.error.isEmpty());
    }

    void providerPollsAndEmitsOnlyInItsWorkerThread()
    {
        QTemporaryDir proc;
        QVERIFY(proc.isValid());
        QVERIFY(writeProc(proc.path()));
        QThread thread;
        auto *provider = new LinuxSystemProvider(proc.path(), 20);
        QPointer<LinuxSystemProvider> lifetime(provider);
        provider->moveToThread(&thread);
        connect(&thread, &QThread::finished, provider, &QObject::deleteLater);
        bool signalsInWorker = true;
        int emissions = 0;
        connect(provider, &LinuxSystemProvider::snapshotReady, provider,
                [&thread, &signalsInWorker, &emissions](const SystemSnapshot &) {
            signalsInWorker = signalsInWorker && QThread::currentThread() == &thread;
            ++emissions;
        }, Qt::DirectConnection);
        thread.start();
        const bool started = QMetaObject::invokeMethod(provider, "start", Qt::BlockingQueuedConnection);
        bool activeTimerInWorker = false;
        QMetaObject::invokeMethod(provider, [provider, &activeTimerInWorker, &thread] {
            auto *timer = provider->findChild<QTimer *>();
            activeTimerInWorker = timer && timer->isActive() && timer->thread() == &thread;
        }, Qt::BlockingQueuedConnection);
        const bool stopped = QMetaObject::invokeMethod(provider, "stop", Qt::BlockingQueuedConnection);
        thread.quit();
        const bool joined = thread.wait(3000);
        if (!joined) {
            qFatal("Hardware provider worker did not stop within three seconds");
        }
        QVERIFY(started && stopped && joined);
        QVERIFY(emissions > 0);
        QVERIFY(signalsInWorker);
        QVERIFY(activeTimerInWorker);
        QVERIFY(lifetime.isNull());
    }

    void modelUpdatesStableRowsWithoutResetAndExpiresStaleValues()
    {
        HardwareModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(model.rowCount(), 2);
        const QPersistentModelIndex cpu = model.index(0, 0);
        const QPersistentModelIndex memory = model.index(1, 0);
        QCOMPARE(role(model, 0, HardwareModel::ItemKeyRole).toString(), QStringLiteral("cpu"));
        QCOMPARE(role(model, 1, HardwareModel::ItemKeyRole).toString(), QStringLiteral("memory"));
        QVERIFY(!role(model, 0, HardwareModel::PercentageRole).isValid());
        QVERIFY(!role(model, 1, HardwareModel::PercentageRole).isValid());
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        QSignalSpy layout(&model, &QAbstractItemModel::layoutChanged);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        auto value = snapshot();
        model.applySnapshot(value);
        QVERIFY(changed.count() > 0);
        QVERIFY(role(model, 0, HardwareModel::AvailableRole).toBool());
        QVERIFY(samePercentage(role(model, 0, HardwareModel::PercentageRole).toDouble(), 25));
        QCOMPARE(role(model, 0, HardwareModel::ObservedAtRole).toDateTime(), value.collectedAtUtc);
        QVERIFY(cpu.isValid() && memory.isValid());
        model.checkStale(value.collectedAtUtc.addMSecs(HardwareModel::staleAfterMs + 1));
        QVERIFY(model.property("stale").toBool());
        QVERIFY(!role(model, 0, HardwareModel::AvailableRole).toBool());
        QVERIFY(!role(model, 0, HardwareModel::PercentageRole).isValid());
        QVERIFY(!role(model, 0, HardwareModel::ObservedAtRole).toDateTime().isValid());
        model.applySnapshot(snapshot(2, 50, 60));
        QVERIFY(!model.property("stale").toBool());
        QVERIFY(samePercentage(role(model, 0, HardwareModel::PercentageRole).toDouble(), 50));
        model.markStopped();
        QVERIFY(!role(model, 0, HardwareModel::AvailableRole).toBool());
        QVERIFY(!role(model, 1, HardwareModel::PercentageRole).isValid());
        QCOMPARE(reset.count(), 0);
        QCOMPARE(layout.count(), 0);
        QCOMPARE(QModelIndex(cpu), model.index(0, 0));
        QCOMPARE(QModelIndex(memory), model.index(1, 0));
    }

    void modelRejectsOutOfOrderDelayedAndInvalidSnapshots()
    {
        HardwareModel model;
        const auto current = snapshot(5, 12.5, 45);
        model.applySnapshot(current);
        model.applySnapshot(snapshot(4, 90, 90));
        model.applySnapshot(snapshot(5, 91, 91));
        auto invalidTime = snapshot(6, 92, 92);
        invalidTime.collectedAtUtc = {};
        model.applySnapshot(invalidTime);
        auto expired = snapshot(7, 93, 93);
        expired.collectedAtUtc = QDateTime::currentDateTimeUtc().addMSecs(-HardwareModel::staleAfterMs - 1000);
        model.applySnapshot(expired);
        auto future = snapshot(8, 94, 94);
        future.collectedAtUtc = QDateTime::currentDateTimeUtc().addSecs(3);
        model.applySnapshot(future);
        QVERIFY(samePercentage(role(model, 0, HardwareModel::PercentageRole).toDouble(), 12.5));
        QCOMPARE(role(model, 0, HardwareModel::ObservedAtRole).toDateTime(), current.collectedAtUtc);
        auto unavailable = snapshot(9);
        unavailable.cpu.available = false;
        unavailable.cpu.error = QStringLiteral("CPU input unavailable");
        model.applySnapshot(unavailable);
        QVERIFY(!role(model, 0, HardwareModel::PercentageRole).isValid());
        QVERIFY(!role(model, 0, HardwareModel::ObservedAtRole).toDateTime().isValid());
        QVERIFY(role(model, 0, HardwareModel::DetailRole).toString().contains(unavailable.cpu.error));
        QVERIFY(role(model, 1, HardwareModel::AvailableRole).toBool());
        auto malformed = snapshot(10, std::numeric_limits<double>::quiet_NaN(), 101);
        model.applySnapshot(malformed);
        QVERIFY(!role(model, 0, HardwareModel::PercentageRole).isValid());
        QVERIFY(!role(model, 1, HardwareModel::PercentageRole).isValid());
    }

    void monitorRunsOnWorkerAndCanStopRestartAndDestroy()
    {
        QTemporaryDir proc;
        QVERIFY(proc.isValid());
        QVERIFY(writeProc(proc.path()));
        HardwareModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        bool sawCpu = false;
        connect(&model, &QAbstractItemModel::dataChanged, &model, [&model, &sawCpu] {
            sawCpu = sawCpu || role(model, 0, HardwareModel::AvailableRole).toBool();
        });
        {
            HardwareMonitor monitor(&model, proc.path(), 20);
            QVERIFY(!monitor.isRunning());
            monitor.start();
            monitor.start();
            QVERIFY(monitor.isRunning());
            QTRY_VERIFY_WITH_TIMEOUT(role(model, 1, HardwareModel::AvailableRole).toBool(), 2000);
            QVERIFY(writeProc(proc.path(), nextStat));
            QTRY_VERIFY_WITH_TIMEOUT(sawCpu, 2000);
            monitor.stop();
            QVERIFY(!monitor.isRunning());
            QVERIFY(!role(model, 0, HardwareModel::AvailableRole).toBool());
            QVERIFY(!role(model, 1, HardwareModel::AvailableRole).toBool());
            QCoreApplication::processEvents();
            QVERIFY(!role(model, 1, HardwareModel::AvailableRole).toBool());
            monitor.stop();
            sawCpu = false;
            monitor.start();
            QVERIFY(monitor.isRunning());
            QTRY_VERIFY_WITH_TIMEOUT(role(model, 1, HardwareModel::AvailableRole).toBool(), 2000);
            QVERIFY(!role(model, 0, HardwareModel::AvailableRole).toBool());
            QVERIFY(writeFile(QDir(proc.path()).filePath(QStringLiteral("stat")), "cpu 1200 0 600 5200 100 50 50 0 200 50\n"));
            QTRY_VERIFY_WITH_TIMEOUT(sawCpu, 2000);
        }
        // A running monitor's destructor must stop its worker before returning.
        QVERIFY(!role(model, 0, HardwareModel::AvailableRole).toBool());
        QVERIFY(!role(model, 1, HardwareModel::AvailableRole).toBool());
    }

    void realProcProviderCollectsWithoutUserConfiguration()
    {
        HardwareModel model;
        HardwareMonitor monitor(&model, QStringLiteral("/proc"), 50);
        monitor.start();
        QTRY_VERIFY_WITH_TIMEOUT(role(model, 1, HardwareModel::AvailableRole).toBool(), 3000);
        QTRY_VERIFY_WITH_TIMEOUT(role(model, 0, HardwareModel::AvailableRole).toBool(), 3000);
        for (int row = 0; row < model.rowCount(); ++row) {
            const double percentage = role(model, row, HardwareModel::PercentageRole).toDouble();
            QVERIFY(std::isfinite(percentage) && percentage >= 0 && percentage <= 100);
            QVERIFY(role(model, row, HardwareModel::ObservedAtRole).toDateTime().isValid());
        }
        monitor.stop();
        QVERIFY(!monitor.isRunning());
    }
};

int main(int argc, char *argv[])
{
    // QAbstractItemModelTester probes standard GUI roles such as QPixmap,
    // even when this particular model exposes only scalar telemetry roles.
    QGuiApplication app(argc, argv);
    HardwareTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "hardware.moc"
