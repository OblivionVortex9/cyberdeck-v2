#include "LinuxVpnProvider.h"
#include "VpnModel.h"
#include "NetworkModel.h"
#include "NetworkMonitor.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPersistentModelIndex>
#include <QSignalSpy>
#include <QRegularExpression>
#include <QTest>
#include <QTextStream>
#include <QTimer>

namespace {
QByteArray sample(const QString &state = QStringLiteral("Running"))
{
    const QJsonObject self{{"ID","self-id"},{"HostName","Fixture local"},{"TailscaleIPs",QJsonArray{"100.64.0.1"}},{"Online",true}};
    const QJsonObject peer{{"ID","peer-id"},{"HostName","Fixture peer"},{"TailscaleIPs",QJsonArray{"100.64.0.2","fd7a:115c:a1e0::2"}},{"Online",true},{"Active",false}};
    return QJsonDocument(QJsonObject{{"BackendState",state},{"Self",self},{"Peer",QJsonObject{{"key-a",peer}}}}).toJson();
}
class Environment final {
public:
    explicit Environment(const QByteArray &value) : present(qEnvironmentVariableIsSet("DM_VPN_FIXTURE")), before(qgetenv("DM_VPN_FIXTURE")) { qputenv("DM_VPN_FIXTURE",value); }
    ~Environment() { if (present) qputenv("DM_VPN_FIXTURE",before); else qunsetenv("DM_VPN_FIXTURE"); }
private: bool present; QByteArray before;
};
VpnConfig processConfig() { VpnConfig c; c.enableNetworkManager=false; c.tailscaleExecutable=QCoreApplication::applicationFilePath(); c.deadlineMs=150; c.intervalMs=10000; return c; }
}

class VpnTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { qRegisterMetaType<VpnSnapshot>(); }
    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }
    void strictBackendAndLiteralPresence()
    {
        auto result=LinuxVpnProvider::parseTailscale(sample());
        QVERIFY(result.available); QCOMPARE(result.readings.size(),2);
        QVERIFY(result.readings[1].connected); QCOMPARE(result.readings[1].statusText,QStringLiteral("Online"));
        auto root=QJsonDocument::fromJson(sample()).object(); auto peers=root["Peer"].toObject(); auto node=peers["key-a"].toObject();
        node["Online"]=QStringLiteral("true"); node["Active"]=true; peers["key-a"]=node; root["Peer"]=peers;
        result=LinuxVpnProvider::parseTailscale(QJsonDocument(root).toJson());
        QVERIFY(!result.readings[1].connected); QCOMPARE(result.readings[1].statusText,QStringLiteral("Unknown"));
        const QMap<QString,QString> states{{"Stopped","Not running"},{"NeedsLogin","Login required"},{"NeedsMachineAuth","Approval required"},{"Starting","Starting"},{"NoState","Unknown"}};
        for(auto it=states.cbegin();it!=states.cend();++it) {
            result=LinuxVpnProvider::parseTailscale(sample(it.key())); QVERIFY(result.available); QCOMPARE(result.readings.size(),1);
            QCOMPARE(result.readings[0].statusText,it.value()); QVERIFY(!result.readings[0].connected);
        }
        QVERIFY(!LinuxVpnProvider::parseTailscale("not json").available);
        QVERIFY(!LinuxVpnProvider::parseTailscale("[]").available);
        QVERIFY(!LinuxVpnProvider::parseTailscale("{}").available);
        QVERIFY(!LinuxVpnProvider::parseTailscale(QByteArray(LinuxVpnProvider::maximumOutput+1,'x')).available);
        root["Peer"]=QJsonArray{}; QVERIFY(!LinuxVpnProvider::parseTailscale(QJsonDocument(root).toJson()).available);
    }
    void peerIdentityDedupAndSelfExclusion()
    {
        auto root=QJsonDocument::fromJson(sample()).object(); auto peers=root["Peer"].toObject();
        peers["rotated-key"]=peers["key-a"];
        auto self=root["Self"].toObject(); self["TailscaleIPs"]=QJsonArray{"100.64.9.9"}; peers["self-copy"]=self;
        auto overlap=peers["key-a"].toObject(); overlap["ID"]="another-id"; overlap["TailscaleIPs"]=QJsonArray{"100.64.0.1"}; peers["same-address"]=overlap;
        root["Peer"]=peers;
        const auto result=LinuxVpnProvider::parseTailscale(QJsonDocument(root).toJson());
        QCOMPARE(result.readings.size(),2); QCOMPARE(result.readings[1].itemKey,QStringLiteral("tailscale:node:peer-id"));
        QCOMPARE(result.readings[1].displayName,QStringLiteral("Fixture peer"));
        QVERIFY(result.readings[1].addresses.contains(QStringLiteral("fd7a:115c:a1e0::2")));
    }
    void zeroPeerTailnetRemainsAvailable()
    {
        auto root=QJsonDocument::fromJson(sample()).object();
        root["Peer"]=QJsonValue::Null;
        auto result=LinuxVpnProvider::parseTailscale(QJsonDocument(root).toJson());
        QVERIFY(result.available); QCOMPARE(result.readings.size(),1); QCOMPARE(result.readings.first().entryKind,QStringLiteral("self"));
        root.remove(QStringLiteral("Peer")); result=LinuxVpnProvider::parseTailscale(QJsonDocument(root).toJson());
        QVERIFY(result.available); QCOMPARE(result.readings.size(),1);
    }
    void networkManagerUsesOnlyOwnActivatedProfileAddresses()
    {
        QVariantMap vpn{{"Id","Office VPN"},{"Uuid","uuid-vpn"},{"Type","vpn"},{"Vpn",true},{"State",uint(2)},
            {"Ip4AddressData",QVariantList{QVariantMap{{"address","192.0.2.9"}}}},
            {"Devices",QVariantList{QVariantMap{{"address","198.51.100.10"}}}}};
        QVariantMap tun=vpn; tun["Type"]="tun"; tun["Uuid"]="uuid-tun";
        QVariantMap wg=vpn; wg["Type"]="wireguard"; wg["Vpn"]=false; wg["Uuid"]="uuid-wg"; wg["State"]=uint(1);
        const auto result=LinuxVpnProvider::parseNetworkManager({vpn,tun,wg,vpn});
        QVERIFY(result.available); QCOMPARE(result.readings.size(),2);
        QCOMPARE(result.readings[0].addresses,QStringLiteral("192.0.2.9")); QVERIFY(!result.readings[0].addresses.contains("198.51"));
        QCOMPARE(result.readings[1].statusText,QStringLiteral("Connecting")); QVERIFY(result.readings[1].addresses.isEmpty());
        QVERIFY(!result.readings[1].connected);
    }
    void modelIncrementalUpdatesAndIndependentStaleness()
    {
        NetworkModel network; auto *model=network.vpnModel(); QSignalSpy resets(model,&QAbstractItemModel::modelReset);
        VpnSnapshot snapshot; snapshot.sequence=1; snapshot.observedAtUtc=QDateTime::currentDateTimeUtc();
        snapshot.readings=LinuxVpnProvider::parseTailscale(sample()).readings; snapshot.summary="Fixture VPN";
        model->applySnapshot(snapshot); QCOMPARE(model->count(),2);
        QPersistentModelIndex peer(model->index(1)); const auto identity=model->data(peer,VpnModel::ItemKeyRole);
        ++snapshot.sequence; snapshot.readings[1].displayName="Renamed peer"; model->applySnapshot(snapshot);
        QCOMPARE(model->data(peer,VpnModel::ItemKeyRole),identity); QCOMPARE(model->data(peer,VpnModel::DisplayNameRole).toString(),QStringLiteral("Renamed peer"));
        QCOMPARE(resets.count(),0);
        NetworkSnapshot raw; raw.sequence=1; raw.collectedAtUtc=QDateTime::currentDateTimeUtc(); network.applySnapshot(raw);
        model->checkStale(snapshot.observedAtUtc.addMSecs(VpnModel::staleAfterMs+1)); QVERIFY(model->stale());
        ++raw.sequence; network.applySnapshot(raw); QVERIFY(model->stale());
        QCOMPARE(model->data(peer,VpnModel::StatusTextRole).toString(),QStringLiteral("Unavailable"));
        auto duplicate=snapshot; ++duplicate.sequence; duplicate.readings.append(duplicate.readings.first()); model->applySnapshot(duplicate); QVERIFY(model->stale());
        ++snapshot.sequence; snapshot.observedAtUtc=QDateTime::currentDateTimeUtc(); model->applySnapshot(snapshot); QVERIFY(!model->stale());
        model->markStopped(); QCOMPARE(model->data(peer,VpnModel::StatusTextRole).toString(),QStringLiteral("Unavailable"));
    }
    void primaryAddressRequiresTheActualDefaultInterface()
    {
        NetworkModel model; NetworkSnapshot snapshot; snapshot.sequence=1; snapshot.collectedAtUtc=QDateTime::currentDateTimeUtc();
        NetworkInterfaceReading other{"tun-fixture","tun-fixture","100.64.0.8","raw",8,true,true};
        NetworkInterfaceReading actual{"lan-fixture","lan-fixture","fe80::1 · 2001:db8::1 · 192.0.2.4","raw",7,true,true};
        snapshot.interfaces={other,actual}; snapshot.defaultIndex=7; model.applySnapshot(snapshot);
        QCOMPARE(model.primaryAddressText(),QStringLiteral("192.0.2.4")); QCOMPARE(model.interfaces()->rowCount(),2);
        ++snapshot.sequence; snapshot.interfaces[1].addresses=QStringLiteral("fe80::1 · 2001:db8::1"); model.applySnapshot(snapshot);
        QCOMPARE(model.primaryAddressText(),QStringLiteral("2001:db8::1"));
        ++snapshot.sequence; snapshot.interfaces[1].addresses=QStringLiteral("fe80::1"); model.applySnapshot(snapshot);
        QCOMPARE(model.primaryAddressText(),QStringLiteral("Unavailable"));
        ++snapshot.sequence; snapshot.defaultIndex=0; model.applySnapshot(snapshot); QCOMPARE(model.primaryAddressText(),QStringLiteral("Unavailable"));
        ++snapshot.sequence; snapshot.defaultIndex=7; snapshot.interfaces[1].up=false; model.applySnapshot(snapshot); QCOMPARE(model.primaryAddressText(),QStringLiteral("Unavailable"));
    }
    void boundedProcesses_data()
    {
        QTest::addColumn<QByteArray>("mode"); QTest::addColumn<bool>("available");
        QTest::newRow("ok")<<QByteArray("ok")<<true;
        QTest::newRow("stopped")<<QByteArray("stopped")<<true;
        QTest::newRow("malformed")<<QByteArray("malformed")<<false;
        QTest::newRow("stdout-limit")<<QByteArray("oversize")<<false;
        QTest::newRow("stderr-limit")<<QByteArray("stderr")<<false;
        QTest::newRow("denied")<<QByteArray("denied")<<false;
        QTest::newRow("deadline")<<QByteArray("hang")<<false;
    }
    void boundedProcesses()
    {
        QFETCH(QByteArray,mode); QFETCH(bool,available); Environment environment(mode);
        LinuxVpnProvider provider(processConfig()); QSignalSpy snapshots(&provider,&LinuxVpnProvider::snapshotReady);
        int ticks=0; QTimer heartbeat; heartbeat.setInterval(5); connect(&heartbeat,&QTimer::timeout,this,[&]{++ticks;}); heartbeat.start();
        provider.start(); QTRY_VERIFY_WITH_TIMEOUT(!snapshots.isEmpty(),2500);
        const auto snapshot=qvariant_cast<VpnSnapshot>(snapshots.last()[0]);
        QCOMPARE(!snapshot.readings.isEmpty(),available);
        if(mode=="ok") QCOMPARE(snapshot.summary,QStringLiteral("1 VPN connection · 1 reported peer"));
        if(mode=="stopped") QCOMPARE(snapshot.summary,QStringLiteral("1 VPN connection · 0 reported peers"));
        if(mode=="oversize" || mode=="stderr") QVERIFY(snapshot.detail.contains(QStringLiteral("exceeds supported size")));
        if(mode=="hang") QVERIFY(ticks>5);
        if(mode=="stopped") QCOMPARE(snapshot.readings.first().statusText,QStringLiteral("Not running"));
        QElapsedTimer elapsed; elapsed.start(); provider.stop(); QVERIFY(elapsed.elapsed()<1500);
        const int count=snapshots.size(); QTest::qWait(30); QCOMPARE(snapshots.size(),count);
    }
    void workerLifecycleCanStopAnInflightQuery()
    {
        Environment environment("hang"); NetworkModel model;
        NetworkConfig network; network.loadUserSettings=false; network.enableNetlink=false; network.internetEnabled=false;
        auto vpn=processConfig(); vpn.deadlineMs=2000;
        NetworkMonitor monitor(&model,nullptr,network,[]{NetworkInventory inventory; inventory.error="fixture no route"; return inventory;},{},vpn);
        monitor.start(); QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(),1000);
        QElapsedTimer timer; timer.start(); monitor.stop(); QVERIFY(timer.elapsed()<1500); QVERIFY(!monitor.isRunning());
        QCOMPARE(model.vpnModel()->summary(),QStringLiteral("VPN discovery stopped"));
        QTest::qWait(50); QCOMPARE(model.vpnModel()->count(),0);
    }
};
int main(int argc,char **argv)
{
    QCoreApplication app(argc,argv);
    if(argc==3 && QByteArray(argv[1])=="status" && QByteArray(argv[2])=="--json") {
        const auto mode=qgetenv("DM_VPN_FIXTURE");
        if(mode=="hang") return app.exec();
        if(mode=="oversize") { auto object=QJsonDocument::fromJson(sample()).object(); object["Padding"]=QString(LinuxVpnProvider::maximumOutput+65536,QLatin1Char('x')); QTextStream(stdout)<<QJsonDocument(object).toJson(); return 0; }
        if(mode=="stderr") { QTextStream(stdout)<<sample(); QTextStream(stderr)<<QByteArray(131072,'x'); return 0; }
        if(mode=="malformed") { QTextStream(stdout)<<"invalid"; return 0; }
        if(mode=="denied") { QTextStream(stderr)<<"permission denied"; return 1; }
        QTextStream(stdout)<<sample(mode=="stopped"?QStringLiteral("Stopped"):QStringLiteral("Running")); return 0;
    }
    VpnTest test; return QTest::qExec(&test,argc,argv);
}
#include "vpn.moc"
