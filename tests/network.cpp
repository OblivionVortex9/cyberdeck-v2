#include "NetworkModel.h"
#include "NetworkMonitor.h"
#include "NetworkTracker.h"
#include <QAbstractItemModelTester>
#include <QGuiApplication>
#include <QPersistentModelIndex>
#include <QSignalSpy>
#include <QRegularExpression>
#include <QTest>
#include <QThread>
#include <QTimer>
#include <QPointer>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QFile>
#include <QSet>
#include <QSettings>
#include <QTextStream>
#include <linux/rtnetlink.h>
#include <linux/if.h>
#include <atomic>
#include <cstring>

namespace {
const auto baseTime = QDateTime::fromMSecsSinceEpoch(1800000000000LL, Qt::UTC);
NetworkProbeResult success(double ms = 12.3) { return {true,1,1,ms,{}}; }
NetworkProbeResult loss() { return {true,1,0,-1,{}}; }
NetworkInventory inventory() {
    NetworkInventory i; i.gateway = QStringLiteral("192.0.2.1"); i.defaultIndex = 2; i.defaultLinkUp = true;
    i.interfaces = {{QStringLiteral("2:example"),QStringLiteral("Example interface"),QStringLiteral("192.0.2.24"),QStringLiteral("Fixture"),2,true}}; return i;
}
NetworkConfig config() { NetworkConfig c; c.loadUserSettings = false; c.enableNetlink = false; c.inventoryIntervalMs=20; c.probeIntervalMs=20; c.recoveryMs=20; return c; }
NetworkSnapshot snapshot(quint64 sequence=1) {
    NetworkSnapshot s; s.sequence=sequence; s.collectedAtUtc=QDateTime::currentDateTimeUtc(); s.interfaces=inventory().interfaces;
    NetworkTracker t; t.configure(QStringLiteral("198.51.100.1"),true); t.inventory(inventory(),s.collectedAtUtc); t.probe(0,success(),s.collectedAtUtc); s.health=t.readings(s.collectedAtUtc); s.summary=QStringLiteral("Fixture"); return s;
}
QByteArray linkMessage(int index, bool up, quint16 type=RTM_NEWLINK) {
    QByteArray bytes(NLMSG_SPACE(sizeof(ifinfomsg)), '\0'); nlmsghdr h{}; h.nlmsg_len=NLMSG_LENGTH(sizeof(ifinfomsg)); h.nlmsg_type=type;
    ifinfomsg m{}; m.ifi_index=index; m.ifi_flags=up ? (IFF_UP|IFF_RUNNING) : 0;
    std::memcpy(bytes.data(),&h,sizeof h); std::memcpy(bytes.data()+NLMSG_HDRLEN,&m,sizeof m); return bytes;
}
}

class NetworkTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { qRegisterMetaType<NetworkSnapshot>(); }
    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }
    void routeSelectionUsesLowestMetricAndRejectsInactiveOrMalformed() {
        const QByteArray data("Iface Destination Gateway Flags RefCnt Use Metric Mask MTU Window IRTT\n"
          "wifi0 00000000 010200C0 0003 0 0 600 00000000 0 0 0\n"
          "wired0 00000000 010100C0 0003 0 0 100 00000000 0 0 0\n"
          "bad0 00000000 FFFFFFFF 0203 0 0 0 00000000 0 0 0\n"
          "off0 00000000 0100007F 0002 0 0 1 00000000 0 0 0\n");
        const auto r=LinuxNetwork::defaultRoute(data); QCOMPARE(r.interfaceName,QStringLiteral("wired0")); QCOMPARE(r.gateway,QStringLiteral("192.0.1.1")); QCOMPARE(r.metric,quint64(100));
        QVERIFY(LinuxNetwork::defaultRoute("wrong data\n").gateway.isEmpty());
        QVERIFY(LinuxNetwork::defaultRoute("x 00000000 0100007F 0003 0 0 nope 00000000 0 0 0\n").gateway.isEmpty());
        const auto direct=LinuxNetwork::defaultRoute("tun9 00000000 00000000 0001 0 0 1 00000000 0 0 0\n");
        QCOMPARE(direct.interfaceName,QStringLiteral("tun9")); QVERIFY(direct.gateway.isEmpty());
        auto onLink=inventory(); onLink.gateway.clear(); NetworkTracker tracker; tracker.configure(QStringLiteral("1.1.1.1"),true);
        tracker.inventory(onLink,baseTime); tracker.probe(1,success(),baseTime); auto rows=tracker.readings(baseTime);
        QCOMPARE(rows[0].statusText,QStringLiteral("Unavailable")); QCOMPARE(rows[1].statusText,QStringLiteral("Reachable"));
    }
    void ipv6OnlyGatewayAndTargetAreSupported() {
        const auto route=LinuxNetwork::defaultIpv6Route("00000000000000000000000000000000 00 00000000000000000000000000000000 00 fe800000000000000000000000000001 00000064 00000000 00000000 00000003 wlan9\n");
        QCOMPARE(route.interfaceName,QStringLiteral("wlan9")); QCOMPARE(route.gateway,QStringLiteral("fe80::1%wlan9"));
        QVERIFY(LinuxNetwork::validTarget(route.gateway)); QVERIFY(LinuxNetwork::validTarget(QStringLiteral("2606:4700:4700::1111")));
        for(const auto &bad: {QStringLiteral(""),QStringLiteral("-x"),QStringLiteral("example.com"),QStringLiteral("224.0.0.1"),QStringLiteral("0.0.0.0"),QStringLiteral("255.255.255.255"),QStringLiteral("::")}) QVERIFY(!LinuxNetwork::validTarget(bad));
    }
    void pingResults_data() {
        QTest::addColumn<QByteArray>("output"); QTest::addColumn<int>("code"); QTest::addColumn<bool>("available"); QTest::addColumn<int>("received");
        QTest::newRow("success") << QByteArray("1 packets transmitted, 1 received, 0% packet loss\nrtt min/avg/max/mdev = 1.1/12.3/14.1/0.1 ms\n") << 0 << true << 1;
        QTest::newRow("zero-latency") << QByteArray("1 packets transmitted, 1 received\nround-trip min/avg/max = 0.0/0.0/0.0 ms\n") << 0 << true << 1;
        QTest::newRow("sent-no-reply") << QByteArray("1 packets transmitted, 0 received, 100% packet loss\n") << 1 << true << 0;
        QTest::newRow("permission") << QByteArray("ping: socket: Operation not permitted\n") << 2 << false << 0;
        QTest::newRow("unrecognized") << QByteArray("not ping") << 0 << false << 0;
        QTest::newRow("missing-timing") << QByteArray("1 packets transmitted, 1 received\n") << 0 << false << 1;
        QTest::newRow("bad-count") << QByteArray("1 packets transmitted, 2 received\n") << 0 << false << 0;
        QTest::newRow("too-large") << QByteArray(20000,'x') << 0 << false << 0;
    }
    void pingResults() {
        QFETCH(QByteArray,output); QFETCH(int,code); QFETCH(bool,available); QFETCH(int,received);
        const auto result=LinuxNetwork::parsePing(output,code); QCOMPARE(result.available,available); if(available) QCOMPARE(result.received,received); else QVERIFY(!result.error.isEmpty());
    }
    void outageEpisodesIgnoreDuplicateEventsAndRequireSustainedRecovery() {
        NetworkTracker t; t.configure(QStringLiteral("1.1.1.1"),true); t.inventory(inventory(),baseTime);
        t.link(false,baseTime.addMSecs(10)); t.link(false,baseTime.addMSecs(15)); t.link(false,baseTime.addMSecs(30));
        QCOMPARE(t.readings(baseTime)[0].disconnectsText,QStringLiteral("1")); QCOMPARE(t.readings(baseTime)[1].disconnectsText,QStringLiteral("1"));
        t.probe(0,loss(),baseTime.addMSecs(40)); // late ping while link is down cannot add another outage or packet.
        t.link(true,baseTime.addMSecs(100)); t.probe(0,success(),baseTime.addMSecs(200)); t.probe(1,success(),baseTime.addMSecs(200));
        QCOMPARE(t.readings(baseTime.addMSecs(200))[0].statusText,QStringLiteral("Recovering"));
        t.link(false,baseTime.addMSecs(300)); t.link(true,baseTime.addMSecs(400));
        t.probe(0,success(),baseTime.addMSecs(500)); t.probe(1,success(),baseTime.addMSecs(500));
        t.probe(0,success(),baseTime.addMSecs(5500)); t.probe(1,success(),baseTime.addMSecs(5500));
        QCOMPARE(t.readings(baseTime.addMSecs(5500))[0].statusText,QStringLiteral("Reachable"));
        t.link(false,baseTime.addMSecs(5600)); QCOMPARE(t.readings(baseTime.addMSecs(5600))[0].disconnectsText,QStringLiteral("2"));
        QCOMPARE(t.readings(baseTime.addMSecs(5600))[1].disconnectsText,QStringLiteral("2"));
        QCOMPARE(t.readings(baseTime.addSecs(3606))[0].disconnectsText,QStringLiteral("0"));
    }
    void unsupportedChecksAreNeitherPacketLossNorStartupOutages() {
        NetworkTracker t; t.configure(QStringLiteral("1.1.1.1"),true); auto i=inventory(); i.defaultLinkUp=false; t.inventory(i,baseTime);
        QCOMPARE(t.readings(baseTime)[0].disconnectsText,QStringLiteral("0")); t.link(true,baseTime.addSecs(1));
        t.probe(0,{false,0,0,-1,QStringLiteral("No ping capability")},baseTime.addSecs(2));
        auto r=t.readings(baseTime.addSecs(2))[0]; QCOMPARE(r.lossText,QStringLiteral("N/A")); QCOMPARE(r.latencyText,QStringLiteral("N/A")); QCOMPARE(r.disconnectsText,QStringLiteral("0"));
        t.probe(0,loss(),baseTime.addSecs(3)); QCOMPARE(t.readings(baseTime.addSecs(3))[0].disconnectsText,QStringLiteral("0"));
        t.probe(0,success(0),baseTime.addSecs(4)); t.probe(0,loss(),baseTime.addSecs(5));
        r=t.readings(baseTime.addSecs(5))[0]; QCOMPARE(r.disconnectsText,QStringLiteral("1")); QCOMPARE(r.lossText,QStringLiteral("66.7%"));
        QCOMPARE(t.readings(baseTime.addSecs(306))[0].lossText,QStringLiteral("N/A"));
    }
    void disabledInternetAndLatencyColorsRemainDistinct() {
        NetworkTracker t; t.configure(QStringLiteral("1.1.1.1"),false); t.inventory(inventory(),baseTime); t.probe(0,success(80),baseTime);
        auto r=t.readings(baseTime); QVERIFY(r[0].latencyText.contains(QStringLiteral("Slow"))); QCOMPARE(r[0].latencyTone,QStringLiteral("#ffd18c"));
        QCOMPARE(r[1].statusText,QStringLiteral("Disabled")); t.link(false,baseTime.addSecs(1)); QCOMPARE(t.readings(baseTime.addSecs(1))[1].disconnectsText,QStringLiteral("0"));
    }
    void unknownInventoryIsNotAnObservedDisconnect() {
        NetworkTracker t; t.configure(QStringLiteral("1.1.1.1"),true); t.inventory(inventory(),baseTime); t.probe(0,success(),baseTime);
        auto unknown=NetworkInventory(); unknown.error=QStringLiteral("Capability unavailable"); t.inventory(unknown,baseTime.addSecs(1));
        auto r=t.readings(baseTime.addSecs(1))[0]; QCOMPARE(r.statusText,QStringLiteral("Unavailable")); QCOMPARE(r.lossText,QStringLiteral("N/A"));
        QCOMPARE(r.latencyText,QStringLiteral("N/A")); QCOMPARE(r.disconnectsText,QStringLiteral("0")); QVERIFY(!t.canProbe());
        t.inventory(inventory(),baseTime.addSecs(2));
        QCOMPARE(t.readings(baseTime.addSecs(2))[0].latencyText,QStringLiteral("N/A"));
        QCOMPARE(t.readings(baseTime.addSecs(2))[0].statusText,QStringLiteral("Checking"));
        t.probe(0,success(),baseTime.addSecs(2)); QCOMPARE(t.readings(baseTime.addSecs(2))[0].disconnectsText,QStringLiteral("0"));
    }
    void netlinkDecoderPreservesBriefDownUpAndRejectsTruncation() {
        const auto bytes=linkMessage(2,false)+linkMessage(2,true); const auto events=LinuxNetwork::linkEvents(bytes);
        QCOMPARE(events.size(),2); QCOMPARE(events[0],qMakePair(2,false)); QCOMPARE(events[1],qMakePair(2,true));
        QVERIFY(LinuxNetwork::linkEvents(bytes.left(10)).isEmpty());
        auto malformed=bytes; nlmsghdr header{}; header.nlmsg_len=999999; std::memcpy(malformed.data(),&header,sizeof header); QVERIFY(LinuxNetwork::linkEvents(malformed).isEmpty());
        QCOMPARE(LinuxNetwork::linkEvents(linkMessage(4,true,RTM_DELLINK))[0],qMakePair(4,false));
        NetworkTracker t; t.configure(QStringLiteral("1.1.1.1"),true); t.inventory(inventory(),baseTime);
        for(const auto &event:events) t.link(event.second,baseTime.addMSecs(1)); QCOMPARE(t.readings(baseTime)[0].disconnectsText,QStringLiteral("1"));
    }
    void modelKeepsStableRowsRejectsOldAndDuplicateIdentitiesAndExpires() {
        NetworkModel model; QAbstractItemModelTester interfaces(model.interfaces(),QAbstractItemModelTester::FailureReportingMode::QtTest);
        QAbstractItemModelTester health(model.health(),QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy resets(model.interfaces(),&QAbstractItemModel::modelReset);
        auto s=snapshot(); model.applySnapshot(s); QVERIFY(model.hasSnapshot()); QCOMPARE(model.interfaces()->rowCount(),1); QCOMPARE(model.health()->rowCount(),2);
        QPersistentModelIndex index=model.interfaces()->index(0,0); const auto timestamp=model.lastUpdatedText();
        auto old=s; old.summary=QStringLiteral("Wrong"); model.applySnapshot(old); QCOMPARE(model.summary(),QStringLiteral("Fixture"));
        auto duplicate=snapshot(2); duplicate.interfaces.append(duplicate.interfaces[0]); model.applySnapshot(duplicate); QCOMPARE(model.lastUpdatedText(),timestamp); QCOMPARE(model.interfaces()->rowCount(),1);
        auto invalid=snapshot(3); invalid.collectedAtUtc={}; model.applySnapshot(invalid); QCOMPARE(model.summary(),QStringLiteral("Fixture"));
        auto delayed=snapshot(4); delayed.collectedAtUtc=QDateTime::currentDateTimeUtc().addSecs(-20); model.applySnapshot(delayed); QCOMPARE(model.summary(),QStringLiteral("Fixture"));
        auto future=snapshot(5); future.collectedAtUtc=QDateTime::currentDateTimeUtc().addSecs(5); model.applySnapshot(future); QCOMPARE(model.summary(),QStringLiteral("Fixture"));
        auto updated=snapshot(6); updated.interfaces[0].displayName=QStringLiteral("New name"); model.applySnapshot(updated); QVERIFY(index.isValid()); QCOMPARE(index.data(NetworkRows::DisplayNameRole).toString(),QStringLiteral("New name")); QCOMPARE(resets.count(),0);
        model.checkStale(updated.collectedAtUtc.addMSecs(NetworkModel::staleAfterMs+1)); QVERIFY(model.stale()); QCOMPARE(model.health()->data(model.health()->index(0,0),NetworkRows::LatencyTextRole).toString(),QStringLiteral("N/A"));
        model.applySnapshot(snapshot(7)); QVERIFY(!model.stale()); model.markStopped(); QCOMPARE(model.interfaces()->data(model.interfaces()->index(0,0),NetworkRows::StatusTextRole).toString(),QStringLiteral("Unavailable"));
        model.reset(); QVERIFY(!model.hasSnapshot()); QCOMPARE(model.health()->data(model.health()->index(0,0),NetworkRows::LastSuccessTextRole).toString(),QStringLiteral("Never"));
    }
    void inventoryOnlySnapshotPreservesHealthPlaceholders() {
        NetworkModel model; auto s=snapshot(); s.health.clear(); model.applySnapshot(s);
        QCOMPARE(model.interfaces()->rowCount(),1); QCOMPARE(model.health()->rowCount(),2);
        QVERIFY(!model.health()->data(model.health()->index(0,0),NetworkRows::LatencyTextRole).toString().isEmpty());
    }
    void monitorCollectsOnlyOnWorkerAndRestartsWithoutLateDelivery() {
        NetworkModel model; std::atomic<bool> offMain{true}; std::atomic<int> reads{0}; auto *main=QThread::currentThread();
        auto reader=[&] { offMain.store(offMain.load() && QThread::currentThread()!=main); reads.fetch_add(1); return inventory(); };
        auto prober=[&](const QString &) { offMain.store(offMain.load() && QThread::currentThread()!=main); return success(); };
        {
            NetworkMonitor monitor(&model,nullptr,config(),reader,prober); monitor.start(); monitor.start();
            QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(),2000); QTRY_VERIFY_WITH_TIMEOUT(reads.load()>=2,2000);
            QCOMPARE(model.health()->data(model.health()->index(0,0),NetworkRows::StatusTextRole).toString(),QStringLiteral("Reachable"));
            monitor.stop(); QVERIFY(!monitor.isRunning()); QCoreApplication::processEvents(); QCOMPARE(model.interfaces()->data(model.interfaces()->index(0,0),NetworkRows::StatusTextRole).toString(),QStringLiteral("Unavailable"));
            monitor.start(); QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(),2000);
        }
        QVERIFY(offMain.load()); QCOMPARE(model.interfaces()->data(model.interfaces()->index(0,0),NetworkRows::StatusTextRole).toString(),QStringLiteral("Unavailable"));
        NetworkMonitor queued(&model,nullptr,config(),reader,prober); queued.start(); QElapsedTimer deadline; deadline.start(); const int initial=reads.load();
        while(reads.load()==initial && deadline.elapsed()<1000) QThread::msleep(1);
        queued.stop(); QCoreApplication::processEvents(); QVERIFY(!model.hasSnapshot());
    }
    void realInventoryWorksWithoutAssumingAnInternetRoute() {
        const auto i=LinuxNetworkProvider::discover(); QSet<QString> ids;
        QTextStream(stdout) << "Native network inventory: " << i.interfaces.size() << " interfaces; "
                            << (i.error.isEmpty() ? QStringLiteral("available") : i.error)
                            << "; default target " << (i.gateway.isEmpty() ? "absent" : "reported") << Qt::endl;
        for(const auto &r:i.interfaces) { QVERIFY(!r.itemKey.isEmpty()); QVERIFY(!r.displayName.isEmpty()); QVERIFY(!ids.contains(r.itemKey)); ids.insert(r.itemKey); }
        QVERIFY(i.gateway.isEmpty() || LinuxNetwork::validTarget(i.gateway));
        NetworkModel model; auto c=config(); c.internetEnabled=false; c.pingExecutable=QStringLiteral("/nonexistent-ping-fixture");
        NetworkMonitor monitor(&model,nullptr,c); monitor.start(); QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(),2000); monitor.stop();
    }
    void missingPingDoesNotCreateAnOutageOrFakeLoss() {
        NetworkModel model; auto c=config(); c.pingExecutable=QStringLiteral("/nonexistent-ping-fixture");
        NetworkMonitor monitor(&model,nullptr,c,[]{return inventory();}); monitor.start();
        QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(),2000);
        QTRY_COMPARE_WITH_TIMEOUT(model.health()->data(model.health()->index(0,0),NetworkRows::StatusTextRole).toString(),QStringLiteral("Unavailable"),2000);
        QVERIFY(model.health()->data(model.health()->index(0,0),NetworkRows::DetailRole).toString().contains(QStringLiteral("could not start")));
        QCOMPARE(model.health()->data(model.health()->index(0,0),NetworkRows::LossTextRole).toString(),QStringLiteral("N/A"));
        QCOMPARE(model.health()->data(model.health()->index(0,0),NetworkRows::DisconnectsTextRole).toString(),QStringLiteral("0")); monitor.stop();
    }
    void asyncPingFailures_data() {
        QTest::addColumn<QString>("target"); QTest::addColumn<QString>("expected");
        QTest::newRow("successful-child") << QStringLiteral("198.51.100.250") << QStringLiteral("Reachable");
        QTest::newRow("permission-child") << QStringLiteral("198.51.100.251") << QStringLiteral("Unavailable");
        QTest::newRow("oversized-child") << QStringLiteral("198.51.100.252") << QStringLiteral("Unavailable");
        QTest::newRow("hung-child") << QStringLiteral("198.51.100.253") << QStringLiteral("Unavailable");
    }
    void asyncPingFailures() {
        QFETCH(QString,target); QFETCH(QString,expected); NetworkModel model; auto c=config(); c.internetEnabled=false;
        c.probeIntervalMs=10000; c.pingExecutable=QCoreApplication::applicationFilePath();
        auto reader=[target] { auto i=inventory(); i.gateway=target; return i; };
        NetworkMonitor monitor(&model,nullptr,c,reader); QElapsedTimer elapsed; elapsed.start(); monitor.start();
        QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(),2000);
        QTRY_COMPARE_WITH_TIMEOUT(model.health()->data(model.health()->index(0,0),NetworkRows::TargetRole).toString(),target,2000);
        QTRY_COMPARE_WITH_TIMEOUT(model.health()->data(model.health()->index(0,0),NetworkRows::StatusTextRole).toString(),expected,4500);
        QVERIFY(elapsed.elapsed()<4500); QCOMPARE(model.health()->data(model.health()->index(0,0),NetworkRows::DisconnectsTextRole).toString(),QStringLiteral("0"));
        if(expected==QStringLiteral("Unavailable")) QCOMPARE(model.health()->data(model.health()->index(0,0),NetworkRows::LossTextRole).toString(),QStringLiteral("N/A"));
        monitor.stop();
    }
    void perUserSettingsCanDisableAndChangeInternetTargetWithoutStartupWrites() {
        QTemporaryDir directory; QVERIFY(directory.isValid()); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,directory.path());
        QSettings settings(QSettings::IniFormat,QSettings::UserScope,QStringLiteral("DesktopMonitor"),QStringLiteral("DesktopMonitorV2"));
        settings.setValue(QStringLiteral("network/internetEnabled"),false); settings.setValue(QStringLiteral("network/internetTarget"),QStringLiteral("198.51.100.77")); settings.sync();
        QFile file(settings.fileName()); QVERIFY(file.open(QIODevice::ReadOnly)); const auto before=file.readAll(); file.close();
        NetworkModel model; auto c=config(); c.loadUserSettings=true; std::atomic<int> internetProbes{0};
        NetworkMonitor monitor(&model,nullptr,c,[]{return inventory();},[&](const QString &target) { if(target==QStringLiteral("198.51.100.77")) ++internetProbes; return success(); });
        monitor.start(); QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(),2000); monitor.stop();
        QCOMPARE(model.health()->data(model.health()->index(1,0),NetworkRows::TargetRole).toString(),QStringLiteral("198.51.100.77")); QCOMPARE(internetProbes.load(),0);
        QVERIFY(file.open(QIODevice::ReadOnly)); QCOMPARE(file.readAll(),before);
    }
};
int main(int argc,char *argv[]) {
    if(argc>=2 && QByteArray(argv[1])=="-n") {
        QCoreApplication app(argc,argv); const QByteArray target(argv[argc-1]);
        if(target=="198.51.100.253") { QThread::sleep(10); return 0; }
        if(target=="198.51.100.251") { QTextStream(stdout)<<"ping: socket: Operation not permitted\n"; return 2; }
        if(target=="198.51.100.252") { QFile f; f.open(stdout,QIODevice::WriteOnly); f.write(QByteArray(20000,'x')); f.flush(); return 0; }
        QTextStream(stdout)<<"1 packets transmitted, 1 received, 0% packet loss\nrtt min/avg/max/mdev = 1.1/12.3/14.1/0.1 ms\n"; return 0;
    }
    QGuiApplication app(argc,argv); NetworkTest test; return QTest::qExec(&test,argc,argv);
}
#include "network.moc"
