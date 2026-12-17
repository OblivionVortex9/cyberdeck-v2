#include "GpuModel.h"
#include "GpuMonitor.h"
#include "GpuProbe.h"
#include <QAbstractItemModelTester>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPersistentModelIndex>
#include <QSaveFile>
#include <QScopeGuard>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>
#include <QThread>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <limits>

namespace {
bool write(const QString &path,const QByteArray &bytes)
{
    QSaveFile file(path);return file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size()&&file.commit();
}
bool adapter(const QString &base,const QString &card,const QString &pci,const QByteArray &value="25",const QByteArray &vendor="0x1002")
{
    const QString device=QDir(base).filePath("devices/"+pci);
    const QString directory=QDir(base).filePath("drm/"+card);
    return QDir().mkpath(device)&&QDir().mkpath(directory)
        &&write(device+"/vendor",vendor)&&write(device+"/gpu_busy_percent",value)
        &&QFile::link(device,directory+"/device");
}
GpuSnapshot sample(quint64 sequence=1,double value=23)
{
    GpuSnapshot snapshot;snapshot.sequence=sequence;snapshot.collectedAtUtc=QDateTime::currentDateTimeUtc();
    snapshot.readings.append({"pci:0000:01:00.0","AMD graphics",true,value,"Source: fixture"});return snapshot;
}
QVariant role(const GpuModel &model,int row,int id){return model.data(model.index(row),id);}
}
class GpuTest final:public QObject {
    Q_OBJECT
private slots:
    void initTestCase(){qRegisterMetaType<GpuSnapshot>();}
    void init(){QTest::failOnWarning(QRegularExpression(QStringLiteral(".*")));}
    void validAndInvalidPercentages_data()
    {
        QTest::addColumn<QByteArray>("input");QTest::addColumn<bool>("valid");QTest::addColumn<double>("value");
        QTest::newRow("zero")<<QByteArray("0\n")<<true<<0.;
        QTest::newRow("full")<<QByteArray("100")<<true<<100.;
        QTest::newRow("fraction")<<QByteArray(" 12.35\n")<<true<<12.35;
        for(const auto &bytes:{QByteArray(),QByteArray("-1"),QByteArray("101"),QByteArray("NaN"),QByteArray("inf"),QByteArray("1e2"),QByteArray("10%"),QByteArray("0x10")})
            QTest::newRow(bytes.isEmpty()?"empty":bytes.constData())<<bytes<<false<<0.;
    }
    void validAndInvalidPercentages()
    {
        QFETCH(QByteArray,input);QFETCH(bool,valid);QFETCH(double,value);double actual=55;
        QCOMPARE(GpuProbe::parsePercentage(input,actual),valid);if(valid)QVERIFY(std::abs(actual-value)<.000001);
    }
    void pciAndNvidiaParsingAreStrictAndRetainUnavailable()
    {
        QCOMPARE(GpuProbe::normalizedPci("00000000:AB:02.7"),QString("0000:ab:02.7"));
        QVERIFY(GpuProbe::normalizedPci("10000000:AB:02.7").isEmpty());
        QVERIFY(GpuProbe::normalizedPci("0:1:2.8").isEmpty());
        QVector<GpuProbe::NvidiaReading> rows;
        QVERIFY(GpuProbe::parseNvidia("GPU-12345678-aaaa, 00000000:01:00.0, 0\nGPU-87654321-bbbb, 00000000:02:00.0, [N/A]\n",rows));
        QCOMPARE(rows.size(),2);QVERIFY(rows[0].available);QCOMPARE(rows[0].percentage,0.);QVERIFY(!rows[1].available);
        QVERIFY(!GpuProbe::parseNvidia("GPU-12345678-aaaa,0000:01:00.0,200\n",rows));
        QVERIFY(!GpuProbe::parseNvidia("GPU-12345678-aaaa,wrong,20\n",rows));
        QVERIFY(!GpuProbe::parseNvidia("GPU-12345678-aaaa,0000:01:00.0,20\nGPU-12345678-aaaa,0000:02:00.0,30\n",rows));
        QVERIFY(rows.isEmpty());
    }
    void physicalIdentitySurvivesCardRenumberAndAliases()
    {
        QTemporaryDir directory;QVERIFY(directory.isValid());
        QVERIFY(adapter(directory.path(),"card0","0000:01:00.0","0"));
        QVERIFY(adapter(directory.path(),"card2","0000:02:00.0","57","0x8086"));
        const QString root=directory.path()+"/drm";
        auto first=GpuProbe::collect(root,"/nonexistent/nvidia-smi");
        QVERIFY(first.error.isEmpty());QCOMPARE(first.readings.size(),2);
        QCOMPARE(first.readings[0].itemKey,QString("pci:0000:01:00.0"));
        QVERIFY(first.readings[0].available);QCOMPARE(first.readings[0].percentage,0.);
        QVERIFY(QDir().rename(root+"/card0",root+"/card8"));
        QVERIFY(QDir().mkpath(root+"/card5"));
        QVERIFY(QFile::link(directory.path()+"/devices/0000:01:00.0",root+"/card5/device"));
        auto after=GpuProbe::collect(root,"/nonexistent/nvidia-smi");
        QCOMPARE(after.readings.size(),2);QCOMPARE(after.readings[0].itemKey,first.readings[0].itemKey);
        QVERIFY(QFile::remove(directory.path()+"/devices/0000:02:00.0/gpu_busy_percent"));
        after=GpuProbe::collect(root,"/nonexistent/nvidia-smi");
        QCOMPARE(after.readings.size(),2);QVERIFY(!after.readings[1].available);QVERIFY(!after.readings[1].detail.isEmpty());
        QVERIFY(write(directory.path()+"/devices/0000:01:00.0/gpu_busy_percent",QByteArray(5000,'9')));
        after=GpuProbe::collect(root,"/nonexistent/nvidia-smi");QVERIFY(!after.readings[0].available);
    }
    void nativeNvidiaFixtureMergesByPciAndSupportsHeadless()
    {
        QTemporaryDir directory;QVERIFY(directory.isValid());
        QVERIFY(adapter(directory.path(),"card3","0000:01:00.0","not exposed","0x10de"));
        auto value=GpuProbe::collect(directory.path()+"/drm",QCoreApplication::applicationFilePath());
        QVERIFY(value.error.isEmpty());QCOMPARE(value.readings.size(),2);
        QCOMPARE(value.readings[0].itemKey,QString("pci:0000:01:00.0"));QVERIFY(value.readings[0].available);QCOMPARE(value.readings[0].percentage,42.);
        QCOMPARE(value.readings[1].itemKey,QString("pci:0000:02:00.0"));QVERIFY(!value.readings[1].available);
        value=GpuProbe::collect(directory.path()+"/missing",QCoreApplication::applicationFilePath());
        QCOMPARE(value.readings.size(),2);QVERIFY(value.error.isEmpty());
    }
    void unknownVendorPciDoesNotCreateDuplicatePhysicalAdapters()
    {
        const auto previous=qgetenv("MONITOR_GPU_TEST_UUID_ONLY");
        const auto restore=qScopeGuard([previous]{if(previous.isNull())qunsetenv("MONITOR_GPU_TEST_UUID_ONLY");else qputenv("MONITOR_GPU_TEST_UUID_ONLY",previous);});
        qputenv("MONITOR_GPU_TEST_UUID_ONLY","1");
        QTemporaryDir directory;QVERIFY(directory.isValid());
        QVERIFY(adapter(directory.path(),"card3","0000:01:00.0","not exposed","0x10de"));
        auto value=GpuProbe::collect(directory.path()+"/drm",QCoreApplication::applicationFilePath());
        QVERIFY(value.error.isEmpty());QCOMPARE(value.readings.size(),1);
        QCOMPARE(value.readings[0].itemKey,QString("pci:0000:01:00.0"));
        QVERIFY(!value.readings[0].available);QVERIFY(value.readings[0].detail.contains("associated"));
        value=GpuProbe::collect(directory.path()+"/headless",QCoreApplication::applicationFilePath());
        QVERIFY(value.error.isEmpty());QCOMPARE(value.readings.size(),1);
        QVERIFY(value.readings[0].itemKey.startsWith("nvidia:GPU-"));
        QVERIFY(value.readings[0].available);QCOMPARE(value.readings[0].percentage,42.);
    }
    void slowOptionalVendorToolIsKilledInsideOuterProbeBudget()
    {
        const auto previous=qgetenv("MONITOR_GPU_TEST_UUID_ONLY");
        const auto restore=qScopeGuard([previous]{if(previous.isNull())qunsetenv("MONITOR_GPU_TEST_UUID_ONLY");else qputenv("MONITOR_GPU_TEST_UUID_ONLY",previous);});
        qputenv("MONITOR_GPU_TEST_UUID_ONLY","hang");
        QTemporaryDir directory;QVERIFY(directory.isValid());
        QVERIFY(adapter(directory.path(),"card0","0000:01:00.0","unsupported","0x10de"));
        QElapsedTimer elapsed;elapsed.start();
        const auto value=GpuProbe::collect(directory.path()+"/drm",QCoreApplication::applicationFilePath());
        QVERIFY(elapsed.elapsed()<2000);QVERIFY(value.error.isEmpty());
        QCOMPARE(value.readings.size(),1);QVERIFY(!value.readings[0].available);
    }
    void protocolRejectsMalformedAndOutOfRangeData()
    {
        auto value=sample();GpuSnapshot decoded;QString error;
        QVERIFY(GpuProbe::decode(GpuProbe::encode(value),decoded,error));QCOMPARE(decoded.readings.size(),1);QCOMPARE(decoded.readings[0].percentage,23.);
        value.readings[0].available=false;
        QVERIFY(GpuProbe::decode(GpuProbe::encode(value),decoded,error));QVERIFY(!decoded.readings[0].available);
        QVERIFY(!GpuProbe::decode("{}",decoded,error));
        QVERIFY(!GpuProbe::decode(QByteArray(70000,'x'),decoded,error));
        value=sample(1,101);QVERIFY(!GpuProbe::decode(GpuProbe::encode(value),decoded,error));
        value=sample();value.readings.append(value.readings[0]);QVERIFY(!GpuProbe::decode(GpuProbe::encode(value),decoded,error));
        value=sample();auto document=QJsonDocument::fromJson(GpuProbe::encode(value)).object();document["version"]=2;
        QVERIFY(!GpuProbe::decode(QJsonDocument(document).toJson(),decoded,error));
    }
    void modelRetainsRowsAcrossUpdatesAndErrorsWithoutReset()
    {
        GpuModel model;QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);
        QSignalSpy resets(&model,&QAbstractItemModel::modelReset);
        QCOMPARE(model.rowCount(),0);QVERIFY(!model.hasSnapshot());
        auto value=sample();model.applySnapshot(value);QCOMPARE(model.rowCount(),1);
        QPersistentModelIndex first=model.index(0);QCOMPARE(role(model,0,GpuModel::PercentageRole).toDouble(),23.);
        value=sample(2,0);value.readings.append({"pci:0000:02:00.0","Intel graphics",false,0,"Unsupported driver"});model.applySnapshot(value);
        QCOMPARE(model.rowCount(),2);QCOMPARE(QModelIndex(first),model.index(0));QVERIFY(role(model,0,GpuModel::AvailableRole).toBool());
        QVERIFY(!role(model,1,GpuModel::PercentageRole).isValid());
        value=sample(3);value.error="Probe failed";model.applySnapshot(value);QCOMPARE(model.rowCount(),2);QVERIFY(!role(model,0,GpuModel::PercentageRole).isValid());
        value=sample(4,70);model.applySnapshot(value);QCOMPARE(model.rowCount(),1);QCOMPARE(QModelIndex(first),model.index(0));
        QCOMPARE(role(model,0,GpuModel::PercentageRole).toDouble(),70.);QCOMPARE(resets.count(),0);
        model.reset();QCOMPARE(model.rowCount(),1);QVERIFY(!role(model,0,GpuModel::PercentageRole).isValid());QVERIFY(!model.hasSnapshot());
    }
    void staleSequenceTimestampAndInvalidValuesAreHonest()
    {
        GpuModel model;auto current=sample(5,11);model.applySnapshot(current);
        model.applySnapshot(sample(4,99));model.applySnapshot(sample(5,99));QCOMPARE(role(model,0,GpuModel::PercentageRole).toDouble(),11.);
        auto old=sample(6);old.collectedAtUtc=old.collectedAtUtc.addMSecs(-GpuModel::staleAfterMs-1000);model.applySnapshot(old);
        auto future=sample(7);future.collectedAtUtc=future.collectedAtUtc.addSecs(3);model.applySnapshot(future);
        QCOMPARE(role(model,0,GpuModel::PercentageRole).toDouble(),11.);
        model.checkStale(current.collectedAtUtc.addMSecs(GpuModel::staleAfterMs+1));QVERIFY(model.stale());QVERIFY(!role(model,0,GpuModel::PercentageRole).isValid());
        model.applySnapshot(sample(8,std::numeric_limits<double>::quiet_NaN()));QVERIFY(!model.stale());QVERIFY(!role(model,0,GpuModel::PercentageRole).isValid());
        model.applySnapshot(sample(9,100));QCOMPARE(role(model,0,GpuModel::PercentageRole).toDouble(),100.);QVERIFY(role(model,0,GpuModel::ObservedAtRole).toDateTime().isValid());
        model.markStopped();QVERIFY(!role(model,0,GpuModel::PercentageRole).isValid());
    }
    void workerLifecycleRestartAndQueuedResults()
    {
        GpuModel model;std::atomic<int> reads{0};std::atomic<bool> offMain{true};auto *mainThread=QThread::currentThread();
        auto reader=[&]{reads.fetch_add(1);offMain.store(offMain.load()&&QThread::currentThread()!=mainThread);return sample();};
        GpuMonitor monitor(&model,nullptr,"/unused",20,reader);
        monitor.start();monitor.start();QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(),2000);QVERIFY(offMain.load());
        QPersistentModelIndex first=model.index(0);monitor.stop();QVERIFY(!monitor.isRunning());
        QCoreApplication::processEvents();QVERIFY(!role(model,0,GpuModel::PercentageRole).isValid());
        monitor.start();QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(),2000);QCOMPARE(QModelIndex(first),model.index(0));monitor.stop();
        reads.store(0);monitor.start();QElapsedTimer wait;wait.start();while(reads.load()==0&&wait.elapsed()<1000)QThread::msleep(1);
        monitor.stop();QCoreApplication::processEvents();QVERIFY(!model.hasSnapshot());
    }
    void failedHelpersAreBounded_data()
    {
        QTest::addColumn<QString>("mode");
        for(const auto &mode:{"--gpu-test-malformed","--gpu-test-oversized","--gpu-test-hang","--gpu-test-exit"})QTest::newRow(mode)<<QString(mode);
    }
    void failedHelpersAreBounded()
    {
        QFETCH(QString,mode);LinuxGpuProvider provider(mode,2000,nullptr,{},QCoreApplication::applicationFilePath());
        QSignalSpy emitted(&provider,&LinuxGpuProvider::snapshotReady);QElapsedTimer elapsed;elapsed.start();provider.sampleNow();
        QVERIFY(elapsed.elapsed()<4500);QCOMPARE(emitted.count(),1);const auto value=qvariant_cast<GpuSnapshot>(emitted[0][0]);QVERIFY(!value.error.isEmpty());
    }
    void actualAutomaticInventoryIsHonestEvenWithoutSupportedHardware()
    {
        QProcess probe;
        probe.start(QDir(QCoreApplication::applicationDirPath()).filePath("desktop-monitor-gpu-probe"),{QStringLiteral("/sys/class/drm")});
        QVERIFY(probe.waitForStarted(2000));QVERIFY(probe.waitForFinished(4000));
        QCOMPARE(probe.exitStatus(),QProcess::NormalExit);QCOMPARE(probe.exitCode(),0);
        GpuSnapshot inventory;QString protocolError;
        QVERIFY2(GpuProbe::decode(probe.readAllStandardOutput(),inventory,protocolError),qPrintable(protocolError));
        GpuModel model;GpuMonitor monitor(&model);monitor.start();QTRY_VERIFY_WITH_TIMEOUT(model.hasSnapshot(),4500);
        // No assumption that a particular host has a GPU, driver or vendor tool.
        QVERIFY(!model.summary().isEmpty());QVERIFY(model.rowCount()<=GpuProbe::adapterLimit);
        for(int row=0;row<model.rowCount();++row){
            QVERIFY(!role(model,row,GpuModel::ItemKeyRole).toString().isEmpty());
            if(role(model,row,GpuModel::AvailableRole).toBool()){const auto p=role(model,row,GpuModel::PercentageRole).toDouble();QVERIFY(std::isfinite(p)&&p>=0&&p<=100);}
            else QVERIFY(!role(model,row,GpuModel::PercentageRole).isValid());
        }monitor.stop();
    }
};
int main(int argc,char *argv[])
{
    if(argc>=2&&QByteArray(argv[1]).startsWith("--gpu-test-")){
        QCoreApplication app(argc,argv);const QByteArray mode(argv[1]);
        if(mode=="--gpu-test-hang"){QThread::sleep(10);return 0;}
        if(mode=="--gpu-test-exit")return 23;
        QFile output;if(!output.open(stdout,QIODevice::WriteOnly))return 2;
        const QByteArray data=mode=="--gpu-test-oversized"?QByteArray(70000,'x'):QByteArray("malformed");
        return output.write(data)==data.size()&&output.flush()?0:2;
    }
    if(argc>=2&&QByteArray(argv[1]).startsWith("--query-gpu=")){
        if(qgetenv("MONITOR_GPU_TEST_UUID_ONLY")=="hang"){QThread::sleep(10);return 0;}
        QFile output;if(!output.open(stdout,QIODevice::WriteOnly))return 2;
        const QByteArray data=qEnvironmentVariableIsSet("MONITOR_GPU_TEST_UUID_ONLY")
            ?QByteArray("GPU-12345678-aaaa, N/A, 42\n")
            :QByteArray("GPU-12345678-aaaa, 00000000:01:00.0, 42\nGPU-87654321-bbbb, 00000000:02:00.0, N/A\n");
        return output.write(data)==data.size()&&output.flush()?0:2;
    }
    QGuiApplication app(argc,argv);GpuTest test;return QTest::qExec(&test,argc,argv);
}
#include "gpu.moc"
