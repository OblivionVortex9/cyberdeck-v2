#include "LinuxWorkspaceProvider.h"
#include "WorkspaceModel.h"
#include "WorkspaceMonitor.h"
#include "WorkspaceProbe.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>
#include <QThread>
#include <QTimeZone>
#include <QTimer>

#include <atomic>
#include <cstdio>
#include <limits>
#include <pwd.h>
#include <time.h>
#include <unistd.h>

namespace {
WorkspaceSnapshot snapshot(quint64 sequence = 1)
{
    WorkspaceSnapshot result;
    result.sequence = sequence;
    result.collectedAtUtc = QDateTime::currentDateTimeUtc();
    result.userAvailable = true;
    result.username = QStringLiteral("fixture-login");
    result.displayName = QStringLiteral("Fixture Person");
    result.userDetail = QStringLiteral("Fixture account record");
    result.deviceAvailable = true;
    result.deviceName = QStringLiteral("fixture-device");
    result.deviceDetail = QStringLiteral("Fixture kernel hostname");
    result.uptimeAvailable = true;
    result.uptimeSeconds = 90061;
    result.uptimeDetail = QStringLiteral("Fixture system boot clock");
    return result;
}

class Environment final
{
public:
    Environment(const char *name, const QByteArray &value)
        : m_name(name), m_existed(qEnvironmentVariableIsSet(name)), m_old(qgetenv(name))
    {
        qputenv(name, value);
    }
    ~Environment()
    {
        if (m_existed) qputenv(m_name.constData(), m_old);
        else qunsetenv(m_name.constData());
    }
private:
    QByteArray m_name;
    bool m_existed;
    QByteArray m_old;
};

class Locale final
{
public:
    explicit Locale(const QLocale &locale) : m_old(QLocale()) { QLocale::setDefault(locale); }
    ~Locale() { QLocale::setDefault(m_old); }
private:
    QLocale m_old;
};

WorkspaceSnapshot sampleProvider(const QString &program = {})
{
    LinuxWorkspaceProvider provider(5000, nullptr, {}, program);
    QSignalSpy emitted(&provider, &LinuxWorkspaceProvider::snapshotReady);
    provider.sampleNow();
    if (emitted.size() != 1) return {};
    return qvariant_cast<WorkspaceSnapshot>(emitted.first().first());
}
}

class WorkspaceTest final : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { qRegisterMetaType<WorkspaceSnapshot>(); }
    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }

    void accountNamesUseOnlyTheFirstGecosFieldAndFallBackToLogin()
    {
        const auto names = WorkspaceProbe::accountNames(QStringLiteral("fixture-login"),
            QStringLiteral("  Taylor Example  ,Office 72,private-phone,private-home-phone"));
        QCOMPARE(names.username, QStringLiteral("fixture-login"));
        QCOMPARE(names.displayName, QStringLiteral("Taylor Example"));
        QVERIFY(!names.displayName.contains(QStringLiteral("private")));
        QCOMPARE(WorkspaceProbe::accountNames(QStringLiteral("fallback-login"), QString()).displayName,
                 QStringLiteral("fallback-login"));
        QCOMPARE(WorkspaceProbe::accountNames(QStringLiteral("fallback-login"), QStringLiteral(",Office,phone")).displayName,
                 QStringLiteral("fallback-login"));
        const auto literal = WorkspaceProbe::accountNames(QStringLiteral("login"), QStringLiteral("<b>Plain name</b>,other"));
        QCOMPARE(literal.displayName, QStringLiteral("<b>Plain name</b>"));
    }

    void textCleaningBoundsControlsAndPreservesUnicode()
    {
        const auto cleaned = WorkspaceProbe::cleanText(QString::fromUtf8(" \tRenée\nExample\r "));
        QVERIFY(cleaned.startsWith(QString::fromUtf8("Renée")));
        QVERIFY(cleaned.endsWith(QStringLiteral("Example")));
        QVERIFY(!cleaned.contains(QLatin1Char('\n')) && !cleaned.contains(QLatin1Char('\r'))
                && !cleaned.contains(QLatin1Char('\t')));
        QCOMPARE(WorkspaceProbe::cleanText(QString(1000, QLatin1Char('x'))).size(), WorkspaceProbe::textLimit);
        QVERIFY(WorkspaceProbe::cleanText(QStringLiteral("  \r\n\t ")).isEmpty());
        const QString emoji = QString::fromUtf8("😀");
        const auto bounded = WorkspaceProbe::cleanText(QString(WorkspaceProbe::textLimit - 1, QLatin1Char('a')) + emoji);
        QVERIFY(bounded.size() <= WorkspaceProbe::textLimit);
        QVERIFY(bounded.isEmpty() || !bounded.back().isHighSurrogate());
        QVERIFY(!QString::fromUtf8(bounded.toUtf8()).contains(QChar::ReplacementCharacter));
        QCOMPARE(WorkspaceProbe::cleanText(QStringLiteral("  <literal>  ")), QStringLiteral("<literal>"));
    }

    void uptimeParsingAcceptsSystemFormatWithoutConfusingIdleCpuTime_data()
    {
        QTest::addColumn<QByteArray>("contents");
        QTest::addColumn<qint64>("expected");
        QTest::newRow("zero") << QByteArray("0.00 0.00\n") << qint64(0);
        QTest::newRow("fraction-floor") << QByteArray("59.99 1000.55\n") << qint64(59);
        QTest::newRow("whole") << QByteArray("86400 120000\n") << qint64(86400);
        QTest::newRow("idle-can-exceed-uptime") << QByteArray("3600.25 72000.50\n") << qint64(3600);
        QTest::newRow("qint64") << QByteArray("9223372036854775807.99 0.00\n") << std::numeric_limits<qint64>::max();
    }
    void uptimeParsingAcceptsSystemFormatWithoutConfusingIdleCpuTime()
    {
        QFETCH(QByteArray, contents);
        QFETCH(qint64, expected);
        qint64 seconds = -1;
        QString error;
        QVERIFY2(WorkspaceProbe::parseUptime(contents, seconds, error), qPrintable(error));
        QCOMPARE(seconds, expected);
        QVERIFY(error.isEmpty());
    }

    void uptimeParsingRejectsInvalidOrOverflowingInput_data()
    {
        QTest::addColumn<QByteArray>("contents");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("missing-idle") << QByteArray("20.0");
        QTest::newRow("negative") << QByteArray("-1.0 0.0");
        QTest::newRow("negative-idle") << QByteArray("1.0 -1.0");
        QTest::newRow("nan") << QByteArray("nan 0");
        QTest::newRow("infinity") << QByteArray("inf 0");
        QTest::newRow("exponent") << QByteArray("1e3 0");
        QTest::newRow("extra-token") << QByteArray("1 2 3");
        QTest::newRow("overflow") << QByteArray("9223372036854775808.0 0");
        QTest::newRow("two-dots") << QByteArray("1.2.3 0");
    }
    void uptimeParsingRejectsInvalidOrOverflowingInput()
    {
        QFETCH(QByteArray, contents);
        qint64 seconds = -1;
        QString error;
        QVERIFY(!WorkspaceProbe::parseUptime(contents, seconds, error));
        QVERIFY(!error.isEmpty());
    }

    void modelFormatsRealZeroAndDayBoundariesWithoutOverflow_data()
    {
        QTest::addColumn<qint64>("seconds");
        QTest::addColumn<QString>("expected");
        QTest::newRow("zero") << qint64(0) << QStringLiteral("0d 0h 0m 0s");
        QTest::newRow("last-second") << qint64(59) << QStringLiteral("0d 0h 0m 59s");
        QTest::newRow("minute") << qint64(60) << QStringLiteral("0d 0h 1m 0s");
        QTest::newRow("hour") << qint64(3600) << QStringLiteral("0d 1h 0m 0s");
        QTest::newRow("day") << qint64(86400) << QStringLiteral("1d 0h 0m 0s");
        QTest::newRow("mixed") << qint64(90061) << QStringLiteral("1d 1h 1m 1s");
    }
    void modelFormatsRealZeroAndDayBoundariesWithoutOverflow()
    {
        QFETCH(qint64, seconds);
        QFETCH(QString, expected);
        Locale locale(QLocale::c());
        WorkspaceModel model;
        auto value = snapshot(); value.uptimeSeconds = seconds;
        model.applySnapshot(value);
        QVERIFY(model.uptimeAvailable());
        QCOMPARE(model.uptimeText(), expected);
        value = snapshot(2); value.uptimeSeconds = std::numeric_limits<qint64>::max();
        model.applySnapshot(value);
        QVERIFY(model.uptimeAvailable());
        QVERIFY(model.uptimeText().contains(QString::number(value.uptimeSeconds / 86400)));
        QVERIFY(!model.uptimeText().contains(QLatin1Char('-')));
    }

    void modelKeepsIndependentAvailabilityAndNormalizesBadValues()
    {
        WorkspaceModel model;
        QVERIFY(!model.hasSnapshot());
        QVERIFY(!model.userAvailable() && !model.deviceAvailable() && !model.uptimeAvailable());
        auto value = snapshot();
        value.userAvailable = false; value.username = QStringLiteral("must-not-survive");
        value.displayName = QStringLiteral("must-not-survive"); value.userDetail = QStringLiteral("Account unavailable fixture");
        model.applySnapshot(value);
        QVERIFY(!model.userAvailable());
        QVERIFY(model.deviceAvailable() && model.uptimeAvailable());
        QVERIFY(model.displayName() != QStringLiteral("must-not-survive"));
        QVERIFY(model.username() != QStringLiteral("must-not-survive"));
        QVERIFY(model.userDetail().contains(QStringLiteral("Account unavailable")));
        value = snapshot(2); value.deviceAvailable = false; value.deviceDetail = QStringLiteral("Hostname unavailable fixture");
        model.applySnapshot(value);
        QVERIFY(model.userAvailable() && !model.deviceAvailable() && model.uptimeAvailable());
        value = snapshot(3); value.username = QStringLiteral(" \n "); value.uptimeSeconds = -1;
        model.applySnapshot(value);
        QVERIFY(!model.userAvailable() && !model.uptimeAvailable());
        QVERIFY(model.deviceAvailable());
        QVERIFY(!model.userDetail().isEmpty() && !model.uptimeDetail().isEmpty());
    }

    void modelRejectsOldAndDelayedSnapshotsAndExpiresWithoutLosingClock()
    {
        WorkspaceModel model;
        auto value = snapshot(5);
        model.applySnapshot(value);
        QVERIFY(model.hasSnapshot() && model.userAvailable());
        const auto checkText = model.lastUpdatedText();
        QSignalSpy state(&model, &WorkspaceModel::stateChanged);
        auto old = snapshot(4); old.deviceName = QStringLiteral("old-device"); model.applySnapshot(old);
        old.sequence = 5; model.applySnapshot(old);
        old = snapshot(6); old.collectedAtUtc = {}; model.applySnapshot(old);
        old = snapshot(7); old.collectedAtUtc = QDateTime::currentDateTimeUtc().addMSecs(-WorkspaceModel::staleAfterMs - 1000); model.applySnapshot(old);
        old = snapshot(8); old.collectedAtUtc = QDateTime::currentDateTimeUtc().addSecs(3); model.applySnapshot(old);
        QCOMPARE(state.count(), 0);
        QCOMPARE(model.deviceName(), value.deviceName);
        QCOMPARE(model.lastUpdatedText(), checkText);
        model.updateClock(QDateTime::currentDateTime());
        const auto clock = model.localTimeText();
        model.checkStale(value.collectedAtUtc.addMSecs(WorkspaceModel::staleAfterMs + 1));
        QVERIFY(model.stale());
        QVERIFY(!model.userAvailable() && !model.deviceAvailable() && !model.uptimeAvailable());
        QCOMPARE(model.localTimeText(), clock);
        model.applySnapshot(snapshot(9));
        QVERIFY(!model.stale() && model.userAvailable());
        model.markStopped();
        QVERIFY(!model.userAvailable() && !model.deviceAvailable() && !model.uptimeAvailable());
        QVERIFY(model.localTimeText() != clock);
        model.reset();
        QVERIFY(!model.hasSnapshot() && !model.stale());
    }

    void clockFollowsLocalDateLocaleAndTimeZoneWithoutChangingSystemClock()
    {
        Locale locale(QLocale(QLocale::French, QLocale::France));
        WorkspaceModel model;
        const QDateTime before(QDate(2030, 12, 31), QTime(23, 59, 59), QTimeZone::systemTimeZone());
        QVERIFY(before.isValid());
        QSignalSpy changed(&model, &WorkspaceModel::clockChanged);
        model.updateClock(before);
        QCOMPARE(model.localTimeText(), QLocale().toString(before.time(), QStringLiteral("HH:mm:ss")));
        QCOMPARE(model.localDateText(), QLocale().toString(before.date(), QLocale::ShortFormat));
        QVERIFY(!model.timeZoneText().isEmpty());
        const auto previousDate = model.localDateText();
        model.updateClock(before.addSecs(1));
        QVERIFY(model.localDateText() != previousDate);
        QCOMPARE(model.localTimeText(), QLocale().toString(QTime(0, 0), QStringLiteral("HH:mm:ss")));
        const auto current = model.localTimeText();
        model.updateClock({});
        QCOMPARE(model.localTimeText(), current);
        model.updateClock(before.addSecs(-3600));
        QCOMPARE(model.localTimeText(), QLocale().toString(before.addSecs(-3600).time(), QStringLiteral("HH:mm:ss")));
        QVERIFY(changed.count() >= 3);
    }

    void protocolRoundTripsLargeUptimeAndDoesNotLeakUnavailableIdentity()
    {
        auto value = snapshot();
        value.uptimeSeconds = 9007199254741115LL;
        value.displayName = QString::fromUtf8("Renée <literal>");
        WorkspaceSnapshot decoded; QString error;
        QVERIFY2(WorkspaceProbe::decode(WorkspaceProbe::encode(value), decoded, error), qPrintable(error));
        QCOMPARE(decoded.uptimeSeconds, value.uptimeSeconds);
        QCOMPARE(decoded.displayName, value.displayName);
        QCOMPARE(decoded.username, value.username);
        value.userAvailable = false;
        value.displayName = QStringLiteral("private stale fixture name");
        value.username = QStringLiteral("private stale fixture login");
        QVERIFY(WorkspaceProbe::decode(WorkspaceProbe::encode(value), decoded, error));
        QVERIFY(!decoded.userAvailable);
        QVERIFY(decoded.displayName.isEmpty() && decoded.username.isEmpty());
    }

    void protocolRejectsMalformedTypesAndBounds_data()
    {
        QTest::addColumn<QByteArray>("payload");
        const auto payload = WorkspaceProbe::encode(snapshot());
        const auto base = QJsonDocument::fromJson(payload).object();
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("malformed") << QByteArray("{");
        QTest::newRow("array") << QByteArray("[]");
        QTest::newRow("oversized") << QByteArray(WorkspaceProbe::outputLimit + 1, 'x');
        auto modified = base; modified.insert(QStringLiteral("version"), 2);
        QTest::newRow("unknown-version") << QJsonDocument(modified).toJson(QJsonDocument::Compact);
        auto user = base.value(QStringLiteral("user")).toObject();
        user.remove(QStringLiteral("available")); modified = base; modified.insert(QStringLiteral("user"), user);
        QTest::newRow("missing-flag") << QJsonDocument(modified).toJson(QJsonDocument::Compact);
        auto device = base.value(QStringLiteral("device")).toObject();
        device.insert(QStringLiteral("available"), QStringLiteral("true")); modified = base; modified.insert(QStringLiteral("device"), device);
        QTest::newRow("wrong-flag-type") << QJsonDocument(modified).toJson(QJsonDocument::Compact);
        auto uptime = base.value(QStringLiteral("uptime")).toObject();
        uptime.insert(QStringLiteral("seconds"), 9007199254741115.0); modified = base; modified.insert(QStringLiteral("uptime"), uptime);
        QTest::newRow("numeric-seconds") << QJsonDocument(modified).toJson(QJsonDocument::Compact);
        uptime.insert(QStringLiteral("seconds"), QStringLiteral("-1")); modified = base; modified.insert(QStringLiteral("uptime"), uptime);
        QTest::newRow("negative-seconds") << QJsonDocument(modified).toJson(QJsonDocument::Compact);
        uptime.insert(QStringLiteral("seconds"), QStringLiteral("9223372036854775808")); modified = base; modified.insert(QStringLiteral("uptime"), uptime);
        QTest::newRow("overflow-seconds") << QJsonDocument(modified).toJson(QJsonDocument::Compact);
        user = base.value(QStringLiteral("user")).toObject();
        user.insert(QStringLiteral("displayName"), QString(WorkspaceProbe::textLimit + 1, 'x')); modified = base; modified.insert(QStringLiteral("user"), user);
        QTest::newRow("oversized-name") << QJsonDocument(modified).toJson(QJsonDocument::Compact);
        user = base.value(QStringLiteral("user")).toObject();
        user.insert(QStringLiteral("displayName"), QStringLiteral("Two\nlines")); modified = base; modified.insert(QStringLiteral("user"), user);
        QTest::newRow("unclean-text") << QJsonDocument(modified).toJson(QJsonDocument::Compact);
        user = base.value(QStringLiteral("user")).toObject();
        user.insert(QStringLiteral("available"), false); modified = base; modified.insert(QStringLiteral("user"), user);
        QTest::newRow("unavailable-identity-leak") << QJsonDocument(modified).toJson(QJsonDocument::Compact);
        modified = base; modified.insert(QStringLiteral("extra"), true);
        QTest::newRow("unknown-key") << QJsonDocument(modified).toJson(QJsonDocument::Compact);
    }
    void protocolRejectsMalformedTypesAndBounds()
    {
        QFETCH(QByteArray, payload);
        WorkspaceSnapshot decoded; QString error;
        QVERIFY(!WorkspaceProbe::decode(payload, decoded, error));
        QVERIFY(!error.isEmpty());
    }

    void providerPollsOnItsWorkerAndNeverReadsDuringConstruction()
    {
        QThread worker;
        std::atomic<int> reads{0};
        std::atomic<bool> onWorker{true};
        auto reader = [&] {
            onWorker.store(onWorker.load() && QThread::currentThread() == &worker);
            reads.fetch_add(1);
            return snapshot();
        };
        auto *provider = new LinuxWorkspaceProvider(20, nullptr, reader);
        QPointer<LinuxWorkspaceProvider> lifetime(provider);
        QCOMPARE(reads.load(), 0);
        provider->moveToThread(&worker);
        connect(&worker, &QThread::finished, provider, &QObject::deleteLater);
        QList<WorkspaceSnapshot> received;
        connect(provider, &LinuxWorkspaceProvider::snapshotReady, this,
                [&received](const WorkspaceSnapshot &value) { received.append(value); }, Qt::QueuedConnection);
        worker.start();
        const bool started = QMetaObject::invokeMethod(provider, "start", Qt::BlockingQueuedConnection);
        bool timerOnWorker = false;
        QMetaObject::invokeMethod(provider, [provider, &worker, &timerOnWorker] {
            const auto *timer = provider->findChild<QTimer *>();
            timerOnWorker = timer && timer->isActive() && timer->thread() == &worker;
        }, Qt::BlockingQueuedConnection);
        const bool repeated = QTest::qWaitFor([&received] { return received.size() >= 2; }, 2000);
        const bool stopped = QMetaObject::invokeMethod(provider, "stop", Qt::BlockingQueuedConnection);
        worker.quit();
        if (!worker.wait(3000)) qFatal("Workspace worker did not stop within three seconds");
        QCoreApplication::processEvents();
        QVERIFY(started && stopped && repeated && timerOnWorker && onWorker.load());
        QVERIFY(lifetime.isNull());
        QVERIFY(received[1].sequence > received[0].sequence);
        QVERIFY(received[0].collectedAtUtc.isValid());
    }

    void monitorRestartsAndDropsAlreadyQueuedResultsOnStop()
    {
        WorkspaceModel model;
        std::atomic<int> reads{0};
        auto reader = [&reads] { reads.fetch_add(1); return snapshot(); };
        {
            WorkspaceMonitor monitor(&model, nullptr, 20, {}, reader);
            QVERIFY(!monitor.isRunning()); QCOMPARE(reads.load(), 0);
            monitor.start(); monitor.start();
            QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(), 2000);
            QVERIFY(model.userAvailable() && model.uptimeAvailable());
            QVERIFY(model.localTimeText() != QStringLiteral("Unavailable"));
            monitor.stop(); monitor.stop();
            QVERIFY(!monitor.isRunning());
            QVERIFY(!model.userAvailable());
            monitor.start();
            QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(), 2000);
        }
        QVERIFY(!model.userAvailable() && !model.deviceAvailable() && !model.uptimeAvailable());
        WorkspaceMonitor queued(&model, nullptr, 20, {}, reader);
        queued.start();
        const auto initial = reads.load();
        QElapsedTimer deadline; deadline.start();
        while (reads.load() == initial && deadline.elapsed() < 1000) QThread::msleep(1);
        queued.stop();
        QVERIFY(reads.load() > initial);
        QVERIFY(!model.hasSnapshot());
        QCoreApplication::processEvents();
        QVERIFY(!model.hasSnapshot());
    }

    void helperFailuresAreBoundedAndUnavailable_data()
    {
        QTest::addColumn<QByteArray>("mode");
        QTest::newRow("malformed") << QByteArray("malformed");
        QTest::newRow("oversized") << QByteArray("oversized");
        QTest::newRow("nonzero") << QByteArray("nonzero");
        QTest::newRow("timeout") << QByteArray("hang");
    }
    void helperFailuresAreBoundedAndUnavailable()
    {
        QFETCH(QByteArray, mode);
        Environment childMode("DESKTOP_MONITOR_WORKSPACE_TEST_CHILD", mode);
        QElapsedTimer duration; duration.start();
        const auto result = sampleProvider(QCoreApplication::applicationFilePath());
        QVERIFY2(duration.elapsed() < 4500, "Workspace helper exceeded the ordinary query timeout budget");
        QVERIFY(result.sequence > 0 && result.collectedAtUtc.isValid());
        QVERIFY(!result.userAvailable && !result.deviceAvailable && !result.uptimeAvailable);
        QVERIFY(!result.userDetail.isEmpty() && !result.deviceDetail.isEmpty() && !result.uptimeDetail.isEmpty());
    }

    void missingHelperDoesNotInventExampleIdentityOrZeroUptime()
    {
        QTemporaryDir directory; QVERIFY(directory.isValid());
        const auto result = sampleProvider(directory.filePath(QStringLiteral("missing-workspace-helper")));
        QVERIFY(!result.userAvailable && !result.deviceAvailable && !result.uptimeAvailable);
        QVERIFY(result.username.isEmpty() && result.displayName.isEmpty() && result.deviceName.isEmpty());
        QVERIFY(!result.userDetail.isEmpty() && !result.uptimeDetail.isEmpty());
    }

    void actualProbeUsesEffectiveAccountInsteadOfSpoofedUserEnvironment()
    {
        // Capture only scalar expectations; never print account or hostname data.
        const auto *record = getpwuid(geteuid());
        const QByteArray expected = record && record->pw_name ? QByteArray(record->pw_name) : QByteArray();
        Environment user("USER", QByteArray("not-the-effective-user-fixture"));
        Environment login("LOGNAME", QByteArray("not-the-effective-user-fixture"));
        Environment sudoUser("SUDO_USER", QByteArray("not-the-effective-user-fixture"));
        timespec bootBefore{};
        const bool haveBootClock = ::clock_gettime(CLOCK_BOOTTIME, &bootBefore) == 0 && bootBefore.tv_sec >= 0;
        const auto result = sampleProvider();
        timespec bootAfter{};
        const bool stillHaveBootClock = ::clock_gettime(CLOCK_BOOTTIME, &bootAfter) == 0 && bootAfter.tv_sec >= 0;
        QVERIFY(result.sequence > 0 && result.collectedAtUtc.isValid());
        if (result.userAvailable) {
            QVERIFY(!expected.isEmpty());
            QVERIFY(result.username == WorkspaceProbe::cleanText(QString::fromLocal8Bit(expected)));
            QVERIFY(result.username != QStringLiteral("not-the-effective-user-fixture"));
            QVERIFY(!result.displayName.isEmpty());
        } else QVERIFY(!result.userDetail.isEmpty());
        QVERIFY(result.deviceAvailable || !result.deviceDetail.isEmpty());
        QVERIFY(result.uptimeAvailable || !result.uptimeDetail.isEmpty());
        if (result.uptimeAvailable) {
            QVERIFY(result.uptimeSeconds >= 0);
            if (haveBootClock && stillHaveBootClock) {
                // This distinguishes real system uptime from time since the
                // newly launched helper or monitor process began running.
                QVERIFY(result.uptimeSeconds >= static_cast<qint64>(bootBefore.tv_sec));
                QVERIFY(result.uptimeSeconds <= static_cast<qint64>(bootAfter.tv_sec));
            }
            const auto second = sampleProvider();
            QVERIFY(second.uptimeAvailable);
            QVERIFY(second.uptimeSeconds >= result.uptimeSeconds);
            QVERIFY(second.uptimeSeconds - result.uptimeSeconds < 10);
        }
    }
};

int main(int argc, char *argv[])
{
    const auto mode = qgetenv("DESKTOP_MONITOR_WORKSPACE_TEST_CHILD");
    if (!mode.isEmpty()) {
        QCoreApplication app(argc, argv);
        if (mode == "hang") { QThread::sleep(10); return 0; }
        if (mode == "nonzero") return 29;
        QFile output;
        if (!output.open(stdout, QIODevice::WriteOnly)) return 30;
        const QByteArray payload = mode == "oversized" ? QByteArray(WorkspaceProbe::outputLimit + 1, 'x') : QByteArray("malformed json");
        return output.write(payload) == payload.size() && output.flush() ? 0 : 31;
    }
    QGuiApplication app(argc, argv);
    WorkspaceTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "workspace.moc"
