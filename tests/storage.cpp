#include "LinuxStorageProvider.h"
#include "StorageModel.h"
#include "StorageMonitor.h"
#include "StorageProbe.h"
#include "StorageSnapshot.h"

#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QSignalSpy>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>
#include <QThread>
#include <QTimer>
#include <QTextStream>

#include <atomic>
#include <cmath>
#include <limits>

namespace {
RawStorageVolume volume(const QString &mount = QStringLiteral("/"),
                        const QByteArray &device = QByteArray("fixture-system"))
{
    RawStorageVolume value;
    value.valid = true;
    value.ready = true;
    value.mountPoint = mount;
    value.device = device;
    value.fileSystemType = QByteArray("fixture-fs");
    value.totalBytes = 1000;
    value.freeBytes = 400;
    value.availableBytes = 300;
    return value;
}

StorageSnapshot snapshot(quint64 sequence = 1, bool shared = false)
{
    StorageSnapshot value;
    value.sequence = sequence;
    value.collectedAtUtc = QDateTime::currentDateTimeUtc();
    value.system = LinuxStorage::normalize(volume());
    value.home = shared ? value.system
                        : LinuxStorage::normalize(volume(QStringLiteral("/home"), QByteArray("fixture-home")));
    return value;
}

QVariant role(const StorageModel &model, int row, int name)
{
    return model.data(model.index(row), name);
}

bool percentageEquals(double value, double expected)
{
    return std::isfinite(value) && std::abs(value - expected) <= .000001;
}
}

class StorageTest final : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        qRegisterMetaType<StorageSnapshot>();
    }

    void init()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral(".*")));
    }

    void storageUsageSeparatesOccupiedAndUserAvailableSpace_data()
    {
        QTest::addColumn<qint64>("total");
        QTest::addColumn<qint64>("free");
        QTest::addColumn<qint64>("available");
        QTest::addColumn<double>("expected");
        QTest::newRow("reserved-space") << qint64(1000) << qint64(200) << qint64(100) << 80.0;
        QTest::newRow("empty") << qint64(1000) << qint64(1000) << qint64(900) << 0.0;
        QTest::newRow("full") << qint64(1000) << qint64(0) << qint64(0) << 100.0;
        QTest::newRow("fractional") << qint64(1000) << qint64(877) << qint64(800) << 12.3;
        const auto maximum = std::numeric_limits<qint64>::max();
        QTest::newRow("qint64-range") << maximum << maximum / 2 << maximum / 2 - 1 << 50.0;
    }

    void storageUsageSeparatesOccupiedAndUserAvailableSpace()
    {
        QFETCH(qint64, total);
        QFETCH(qint64, free);
        QFETCH(qint64, available);
        QFETCH(double, expected);
        auto raw = volume();
        raw.totalBytes = total;
        raw.freeBytes = free;
        raw.availableBytes = available;
        const auto reading = LinuxStorage::normalize(raw);
        QVERIFY2(reading.available, qPrintable(reading.error));
        QVERIFY(percentageEquals(reading.percentage, expected));
        QCOMPARE(reading.totalBytes, total);
        QCOMPARE(reading.freeBytes, free);
        QCOMPARE(reading.availableBytes, available);
        QVERIFY(reading.error.isEmpty());
    }

    void storageNormalizerRejectsInvalidValues_data()
    {
        QTest::addColumn<bool>("valid");
        QTest::addColumn<bool>("ready");
        QTest::addColumn<qint64>("total");
        QTest::addColumn<qint64>("free");
        QTest::addColumn<qint64>("available");
        QTest::newRow("invalid-volume") << false << true << qint64(100) << qint64(40) << qint64(30);
        QTest::newRow("not-ready") << true << false << qint64(100) << qint64(40) << qint64(30);
        QTest::newRow("zero-total") << true << true << qint64(0) << qint64(0) << qint64(0);
        QTest::newRow("unknown-total") << true << true << qint64(-1) << qint64(0) << qint64(0);
        QTest::newRow("unknown-free") << true << true << qint64(100) << qint64(-1) << qint64(0);
        QTest::newRow("unknown-available") << true << true << qint64(100) << qint64(40) << qint64(-1);
        QTest::newRow("free-exceeds-total") << true << true << qint64(100) << qint64(101) << qint64(30);
        QTest::newRow("available-exceeds-free") << true << true << qint64(100) << qint64(40) << qint64(41);
        QTest::newRow("available-exceeds-total") << true << true << qint64(100) << qint64(40) << qint64(101);
    }

    void storageNormalizerRejectsInvalidValues()
    {
        QFETCH(bool, valid);
        QFETCH(bool, ready);
        QFETCH(qint64, total);
        QFETCH(qint64, free);
        QFETCH(qint64, available);
        auto raw = volume();
        raw.valid = valid;
        raw.ready = ready;
        raw.totalBytes = total;
        raw.freeBytes = free;
        raw.availableBytes = available;
        const auto reading = LinuxStorage::normalize(raw);
        QVERIFY(!reading.available);
        QVERIFY(!reading.error.isEmpty());
    }

    void readOnlyIsInformationAndMissingIdentityDoesNotInventAFailure()
    {
        auto raw = volume();
        raw.readOnly = true;
        auto reading = LinuxStorage::normalize(raw);
        QVERIFY2(reading.available, qPrintable(reading.error));
        QVERIFY(reading.readOnly);
        raw.device.clear();
        raw.fileSystemType.clear();
        reading = LinuxStorage::normalize(raw);
        QVERIFY(reading.available);
        QVERIFY(percentageEquals(reading.percentage, 60.0));
        raw.mountPoint.clear();
        reading = LinuxStorage::normalize(raw);
        QVERIFY(!reading.available);
        QVERIFY(!reading.error.isEmpty());
        raw.mountPoint = QStringLiteral("/");
        raw.error = QStringLiteral("Storage query failed");
        reading = LinuxStorage::normalize(raw);
        QVERIFY(!reading.available);
        QVERIFY(reading.error.contains(raw.error));
    }

    void modelCombinesOnlyConfirmedSharedVolumesAndKeepsSystemIdentity()
    {
        StorageModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(model.rowCount(), 2);
        QVERIFY(!model.hasSnapshot());
        const QPersistentModelIndex system = model.index(0);
        const QPersistentModelIndex originalHome = model.index(1);
        QCOMPARE(role(model, 0, StorageModel::ItemKeyRole).toString(), QStringLiteral("system"));
        QCOMPARE(role(model, 1, StorageModel::ItemKeyRole).toString(), QStringLiteral("home"));
        QVERIFY(!role(model, 0, StorageModel::PercentageRole).isValid());
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QSignalSpy layouts(&model, &QAbstractItemModel::layoutChanged);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(&model, &QAbstractItemModel::rowsRemoved);
        auto separate = snapshot();
        model.applySnapshot(separate);
        QVERIFY(model.hasSnapshot());
        QCOMPARE(model.rowCount(), 2);
        QVERIFY(role(model, 0, StorageModel::AvailableRole).toBool());
        QVERIFY(role(model, 1, StorageModel::AvailableRole).toBool());
        QVERIFY(!changed.isEmpty());
        QCOMPARE(role(model, 0, StorageModel::ObservedAtRole).toDateTime(), separate.collectedAtUtc);
        model.applySnapshot(snapshot(2, true));
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(QModelIndex(system), model.index(0));
        QVERIFY(!originalHome.isValid());
        QCOMPARE(removed.count(), 1);
        const auto combinedLabel = role(model, 0, StorageModel::DisplayNameRole).toString();
        QVERIFY(!combinedLabel.isEmpty());
        model.applySnapshot(snapshot(3, false));
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(QModelIndex(system), model.index(0));
        QCOMPARE(inserted.count(), 1);
        const QPersistentModelIndex newHome = model.index(1);
        model.applySnapshot(snapshot(4, false));
        QCOMPARE(QModelIndex(newHome), model.index(1));
        QCOMPARE(resets.count(), 0);
        QCOMPARE(layouts.count(), 0);
    }

    void modelDoesNotHideAnUnavailableHomeOrAnUncertainIdentity()
    {
        StorageModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.applySnapshot(snapshot(1, true));
        QCOMPARE(model.rowCount(), 1);
        auto partial = snapshot(2, true);
        partial.home.available = false;
        partial.home.error = QStringLiteral("Home volume unavailable");
        model.applySnapshot(partial);
        QCOMPARE(model.rowCount(), 2);
        QVERIFY(role(model, 0, StorageModel::AvailableRole).toBool());
        QVERIFY(!role(model, 1, StorageModel::AvailableRole).toBool());
        QVERIFY(!role(model, 1, StorageModel::PercentageRole).isValid());
        QVERIFY(role(model, 1, StorageModel::DetailRole).toString().contains(partial.home.error));
        auto uncertain = snapshot(3, true);
        uncertain.system.device.clear();
        uncertain.home.device.clear();
        model.applySnapshot(uncertain);
        QCOMPARE(model.rowCount(), 2);
        QVERIFY(role(model, 0, StorageModel::AvailableRole).toBool());
        QVERIFY(role(model, 1, StorageModel::AvailableRole).toBool());
        auto distinctSubvolumes = snapshot(4, true);
        distinctSubvolumes.system.subvolume = QByteArray("system-subvolume");
        distinctSubvolumes.home.subvolume = QByteArray("home-subvolume");
        model.applySnapshot(distinctSubvolumes);
        QCOMPARE(model.rowCount(), 2);
        auto unknownFilesystem = snapshot(5, true);
        unknownFilesystem.system.fileSystemType.clear();
        unknownFilesystem.home.fileSystemType.clear();
        model.applySnapshot(unknownFilesystem);
        QCOMPARE(model.rowCount(), 2);
        auto differentAccess = snapshot(6, true);
        differentAccess.home.readOnly = true;
        model.applySnapshot(differentAccess);
        QCOMPARE(model.rowCount(), 2);
    }

    void modelRejectsOldDelayedInvalidAndInconsistentReadingsAndExpires()
    {
        StorageModel model;
        const auto initial = snapshot(5, false);
        model.applySnapshot(initial);
        model.applySnapshot(snapshot(4, true));
        model.applySnapshot(snapshot(5, true));
        auto expired = snapshot(6, true);
        expired.collectedAtUtc = QDateTime::currentDateTimeUtc().addMSecs(-StorageModel::staleAfterMs - 1000);
        model.applySnapshot(expired);
        auto missingTime = snapshot(7, true);
        missingTime.collectedAtUtc = {};
        model.applySnapshot(missingTime);
        auto future = snapshot(8, true);
        future.collectedAtUtc = QDateTime::currentDateTimeUtc().addSecs(3);
        model.applySnapshot(future);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(role(model, 0, StorageModel::ObservedAtRole).toDateTime(), initial.collectedAtUtc);
        model.checkStale(initial.collectedAtUtc.addMSecs(StorageModel::staleAfterMs + 1));
        QVERIFY(model.stale());
        for (int row = 0; row < model.rowCount(); ++row) {
            QVERIFY(!role(model, row, StorageModel::AvailableRole).toBool());
            QVERIFY(!role(model, row, StorageModel::PercentageRole).isValid());
            QVERIFY(!role(model, row, StorageModel::ObservedAtRole).toDateTime().isValid());
        }
        model.applySnapshot(snapshot(9, false));
        QVERIFY(!model.stale());
        QVERIFY(role(model, 0, StorageModel::AvailableRole).toBool());
        auto bad = snapshot(10, false);
        bad.system.percentage = std::numeric_limits<double>::quiet_NaN();
        bad.home.percentage = 70.0; // Counts still describe 60% occupied.
        model.applySnapshot(bad);
        QVERIFY(!role(model, 0, StorageModel::PercentageRole).isValid());
        QVERIFY(!role(model, 1, StorageModel::PercentageRole).isValid());
        bad = snapshot(11, false);
        bad.system.percentage = -1;
        bad.home.percentage = 101;
        model.applySnapshot(bad);
        QVERIFY(!role(model, 0, StorageModel::PercentageRole).isValid());
        QVERIFY(!role(model, 1, StorageModel::PercentageRole).isValid());
        model.applySnapshot(snapshot(12, false));
        model.markStopped();
        QVERIFY(!role(model, 0, StorageModel::PercentageRole).isValid());
        model.reset();
        QVERIFY(!model.hasSnapshot());
        QCOMPARE(model.rowCount(), 2);
    }

    void probeProtocolRetainsLargeCountsAndBinaryMetadata()
    {
        RawStoragePair original{volume(), volume(QStringLiteral("/home"), QByteArray("fixture-home"))};
        original.system.totalBytes = std::numeric_limits<qint64>::max();
        original.system.freeBytes = 9007199254740993LL;
        original.system.availableBytes = 9007199254740992LL;
        original.system.device = QByteArray::fromHex("00646576ff");
        original.system.subvolume = QByteArray::fromHex("00fe10");
        original.home.readOnly = true;
        original.home.error = QString::fromUtf8("Volume is temporarily unavailable — retrying");
        RawStoragePair result;
        QString error;
        const auto payload = StorageProbe::encode(original);
        QVERIFY(!payload.isEmpty() && payload.size() <= StorageProbe::outputLimit);
        QVERIFY2(StorageProbe::decode(payload, result, error), qPrintable(error));
        QVERIFY(error.isEmpty());
        QCOMPARE(result.system.totalBytes, original.system.totalBytes);
        QCOMPARE(result.system.freeBytes, original.system.freeBytes);
        QCOMPARE(result.system.availableBytes, original.system.availableBytes);
        QCOMPARE(result.system.device, original.system.device);
        QCOMPARE(result.system.subvolume, original.system.subvolume);
        QCOMPARE(result.system.mountPoint, original.system.mountPoint);
        QCOMPARE(result.system.fileSystemType, original.system.fileSystemType);
        QCOMPARE(result.home.error, original.home.error);
        QCOMPARE(result.home.readOnly, original.home.readOnly);
    }

    void probeProtocolRejectsMalformedResults_data()
    {
        QTest::addColumn<QByteArray>("payload");
        const auto valid = StorageProbe::encode({volume(), volume()});
        const auto object = QJsonDocument::fromJson(valid).object();
        QTest::newRow("broken-json") << QByteArray("{");
        QTest::newRow("wrong-root-type") << QByteArray("[]");
        QTest::newRow("output-cap") << QByteArray(StorageProbe::outputLimit + 1, 'x');
        auto changed = object;
        changed.insert(QStringLiteral("version"), 2);
        QTest::newRow("unknown-version") << QJsonDocument(changed).toJson(QJsonDocument::Compact);
        changed = object;
        changed.remove(QStringLiteral("home"));
        QTest::newRow("missing-home") << QJsonDocument(changed).toJson(QJsonDocument::Compact);
        changed = object;
        changed.insert(QStringLiteral("extra"), true);
        QTest::newRow("unknown-top-key") << QJsonDocument(changed).toJson(QJsonDocument::Compact);
        auto system = object.value(QStringLiteral("system")).toObject();
        system.remove(QStringLiteral("valid"));
        changed = object;
        changed.insert(QStringLiteral("system"), system);
        QTest::newRow("missing-flag") << QJsonDocument(changed).toJson(QJsonDocument::Compact);
        system = object.value(QStringLiteral("system")).toObject();
        system.insert(QStringLiteral("ready"), QStringLiteral("true"));
        changed = object;
        changed.insert(QStringLiteral("system"), system);
        QTest::newRow("wrong-flag-type") << QJsonDocument(changed).toJson(QJsonDocument::Compact);
        system = object.value(QStringLiteral("system")).toObject();
        system.insert(QStringLiteral("totalBytes"), 1000);
        changed = object;
        changed.insert(QStringLiteral("system"), system);
        QTest::newRow("numeric-byte-count") << QJsonDocument(changed).toJson(QJsonDocument::Compact);
        system = object.value(QStringLiteral("system")).toObject();
        system.insert(QStringLiteral("totalBytes"), QStringLiteral("9223372036854775808"));
        changed = object;
        changed.insert(QStringLiteral("system"), system);
        QTest::newRow("overflow-byte-count") << QJsonDocument(changed).toJson(QJsonDocument::Compact);
        system = object.value(QStringLiteral("system")).toObject();
        system.insert(QStringLiteral("totalBytes"), QStringLiteral("1e3"));
        changed = object;
        changed.insert(QStringLiteral("system"), system);
        QTest::newRow("exponential-byte-count") << QJsonDocument(changed).toJson(QJsonDocument::Compact);
        system = object.value(QStringLiteral("system")).toObject();
        system.insert(QStringLiteral("device"), QStringLiteral("***"));
        changed = object;
        changed.insert(QStringLiteral("system"), system);
        QTest::newRow("invalid-base64") << QJsonDocument(changed).toJson(QJsonDocument::Compact);
        system = object.value(QStringLiteral("system")).toObject();
        system.insert(QStringLiteral("extra"), false);
        changed = object;
        changed.insert(QStringLiteral("system"), system);
        QTest::newRow("unknown-volume-key") << QJsonDocument(changed).toJson(QJsonDocument::Compact);
    }

    void probeProtocolRejectsMalformedResults()
    {
        QFETCH(QByteArray, payload);
        RawStoragePair pair;
        QString error;
        QVERIFY(!StorageProbe::decode(payload, pair, error));
        QVERIFY(!error.isEmpty());
    }

    void providerPollsOnlyInItsWorkerAndDiscoversTheCurrentHome()
    {
        QThread thread;
        QStringList paths;
        std::atomic<bool> readerOnWorker{true};
        auto reader = [&thread, &paths, &readerOnWorker](const QString &path) {
            readerOnWorker.store(readerOnWorker.load() && QThread::currentThread() == &thread);
            paths.append(path);
            return volume();
        };
        auto *provider = new LinuxStorageProvider(QStringLiteral("/"), {}, 20, nullptr, reader);
        QPointer<LinuxStorageProvider> lifetime(provider);
        provider->moveToThread(&thread);
        connect(&thread, &QThread::finished, provider, &QObject::deleteLater);
        QList<StorageSnapshot> received;
        connect(provider, &LinuxStorageProvider::snapshotReady, this,
                [&received](const StorageSnapshot &value) { received.append(value); }, Qt::QueuedConnection);
        thread.start();
        const bool started = QMetaObject::invokeMethod(provider, "start", Qt::BlockingQueuedConnection);
        bool timerOnWorker = false;
        QMetaObject::invokeMethod(provider, [provider, &thread, &timerOnWorker] {
            auto *timer = provider->findChild<QTimer *>();
            timerOnWorker = timer && timer->isActive() && timer->thread() == &thread;
        }, Qt::BlockingQueuedConnection);
        const bool receivedRepeated = QTest::qWaitFor([&received] { return received.size() >= 2; }, 2000);
        const bool stopped = QMetaObject::invokeMethod(provider, "stop", Qt::BlockingQueuedConnection);
        thread.quit();
        if (!thread.wait(3000)) qFatal("Storage worker did not stop within three seconds");
        QCoreApplication::processEvents();
        QVERIFY(started && stopped && receivedRepeated);
        QVERIFY(readerOnWorker.load());
        QVERIFY(timerOnWorker);
        QVERIFY(lifetime.isNull());
        QVERIFY(paths.size() >= 4);
        QCOMPARE(paths.at(0), QStringLiteral("/"));
        QCOMPARE(paths.at(1), QDir::homePath());
        QVERIFY(!paths.at(1).isEmpty());
        for (int sample = 0; sample < received.size(); ++sample) {
            QVERIFY(received.at(sample).system.available && received.at(sample).home.available);
            QVERIFY(received.at(sample).collectedAtUtc.isValid());
            QCOMPARE(received.at(sample).sequence, quint64(sample + 1));
        }
    }

    void monitorPreservesRowsAcrossRestartAndDropsStoppedResults()
    {
        StorageModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        const QPersistentModelIndex system = model.index(0);
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        std::atomic<int> used{600};
        auto reader = [&used](const QString &path) {
            auto raw = volume(path, path.toUtf8());
            raw.freeBytes = raw.totalBytes - used.load();
            raw.availableBytes = raw.freeBytes;
            return raw;
        };
        {
            StorageMonitor monitor(&model, QStringLiteral("/system-fixture"), QStringLiteral("/home-fixture"), 20,
                                   nullptr, reader);
            monitor.start();
            monitor.start();
            QVERIFY(monitor.isRunning());
            QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(), 2000);
            QCOMPARE(model.rowCount(), 2);
            QVERIFY(role(model, 0, StorageModel::AvailableRole).toBool());
            used.store(700);
            QTRY_VERIFY_WITH_TIMEOUT(percentageEquals(role(model, 0, StorageModel::PercentageRole).toDouble(), 70), 2000);
            monitor.stop();
            monitor.stop();
            QVERIFY(!monitor.isRunning());
            QCoreApplication::processEvents();
            QVERIFY(!role(model, 0, StorageModel::PercentageRole).isValid());
            QVERIFY(!role(model, 1, StorageModel::PercentageRole).isValid());
            used.store(500);
            monitor.start();
            QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(), 2000);
            QTRY_VERIFY_WITH_TIMEOUT(percentageEquals(role(model, 0, StorageModel::PercentageRole).toDouble(), 50), 2000);
            QCOMPARE(QModelIndex(system), model.index(0));
        }
        QVERIFY(!role(model, 0, StorageModel::PercentageRole).isValid());
        QVERIFY(!role(model, 1, StorageModel::PercentageRole).isValid());
        QCOMPARE(resets.count(), 0);
    }

    void stoppedWorkerCannotDeliverAlreadyQueuedResults()
    {
        StorageModel model;
        std::atomic<int> reads{0};
        auto reader = [&reads](const QString &) {
            reads.fetch_add(1);
            return volume();
        };
        StorageMonitor monitor(&model, QStringLiteral("/"), {}, 20, nullptr, reader);
        monitor.start();
        // Let the worker produce a queued result while deliberately keeping
        // this GUI thread out of its event loop. Stop must invalidate it.
        QElapsedTimer deadline;
        deadline.start();
        while (reads.load() < 2 && deadline.elapsed() < 1000) QThread::msleep(1);
        monitor.stop();
        QVERIFY(reads.load() >= 2);
        QVERIFY(!model.hasSnapshot());
        QCoreApplication::processEvents();
        QVERIFY(!model.hasSnapshot());
        QVERIFY(!role(model, 0, StorageModel::PercentageRole).isValid());
        QVERIFY(!monitor.isRunning());
    }

    void helperFailuresAreBoundedAndUnavailable_data()
    {
        QTest::addColumn<QString>("path");
        QTest::newRow("malformed") << QStringLiteral("--storage-test-probe-malformed");
        QTest::newRow("failed-exit") << QStringLiteral("--storage-test-probe-failed");
        QTest::newRow("oversized") << QStringLiteral("--storage-test-probe-oversized");
        QTest::newRow("timeout") << QStringLiteral("--storage-test-probe-hang");
    }

    void helperFailuresAreBoundedAndUnavailable()
    {
        QFETCH(QString, path);
        LinuxStorageProvider provider(path, {}, 5000, nullptr, {}, QCoreApplication::applicationFilePath());
        QSignalSpy emitted(&provider, &LinuxStorageProvider::snapshotReady);
        QElapsedTimer duration;
        duration.start();
        provider.sampleNow();
        QVERIFY2(duration.elapsed() < 4500, "A failed filesystem helper exceeded its bounded query budget");
        QCOMPARE(emitted.count(), 1);
        const auto result = qvariant_cast<StorageSnapshot>(emitted.first().at(0));
        QVERIFY(!result.system.available && !result.home.available);
        QVERIFY(!result.system.error.isEmpty() && !result.home.error.isEmpty());
        QVERIFY(result.collectedAtUtc.isValid());
    }

    void realStorageProviderCollectsRootAndCurrentHomeWithoutConfiguration()
    {
        StorageModel model;
        StorageMonitor monitor(&model);
        monitor.start();
        QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(), 4500);
        QVERIFY(model.rowCount() >= 1 && model.rowCount() <= 2);
        for (int row = 0; row < model.rowCount(); ++row) {
            QVERIFY2(role(model, row, StorageModel::AvailableRole).toBool(),
                     qPrintable(role(model, row, StorageModel::DetailRole).toString()));
            const auto percentage = role(model, row, StorageModel::PercentageRole).toDouble();
            QVERIFY(std::isfinite(percentage) && percentage >= 0 && percentage <= 100);
            QVERIFY(role(model, row, StorageModel::ObservedAtRole).toDateTime().isValid());
        }
        monitor.stop();
        QVERIFY(!monitor.isRunning());
    }

    void missingHelperDoesNotMasqueradeAsZeroUsage()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        LinuxStorageProvider provider(QStringLiteral("/"), {}, 5000, nullptr, {},
                                      directory.filePath(QStringLiteral("missing-storage-helper")));
        QSignalSpy emitted(&provider, &LinuxStorageProvider::snapshotReady);
        provider.sampleNow();
        QCOMPARE(emitted.count(), 1);
        const auto result = qvariant_cast<StorageSnapshot>(emitted.first().at(0));
        QVERIFY(!result.system.available && !result.home.available);
        QVERIFY(!result.system.error.isEmpty() && !result.home.error.isEmpty());
    }
};

int main(int argc, char *argv[])
{
    if (argc >= 2 && QByteArray(argv[1]).startsWith("--storage-test-probe-")) {
        QCoreApplication app(argc, argv);
        const QByteArray mode(argv[1]);
        if (mode == "--storage-test-probe-hang") {
            QThread::sleep(10); // The provider must kill this child within its query budget.
            return 0;
        }
        if (mode == "--storage-test-probe-failed") return 23;
        QFile output;
        if (!output.open(stdout, QIODevice::WriteOnly)) return 24;
        const QByteArray payload = mode == "--storage-test-probe-oversized"
            ? QByteArray(StorageProbe::outputLimit + 1, 'x') : QByteArray("not valid JSON\n");
        return output.write(payload) == payload.size() && output.flush() ? 0 : 25;
    }
    QGuiApplication app(argc, argv);
    StorageTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "storage.moc"
