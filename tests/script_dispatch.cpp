#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>
#include <QTextStream>

namespace {
QString after(const QStringList &args,const QString &flag){const int i=args.indexOf(flag);return i>=0&&i+1<args.size()?args[i+1]:QString();}
int configured(const char *name){bool ok=false;const int code=qEnvironmentVariableIntValue(name,&ok);return ok?code:0;}
bool record(const QString &role,const QStringList &args){
    QFile file(qEnvironmentVariable("DM_SCRIPT_LOG"));if(!file.open(QIODevice::Append))return false;
    const QJsonObject entry{{"role",role},{"args",QJsonArray::fromStringList(args)},
        {"destdir",qEnvironmentVariableIsSet("DESTDIR")},{"installMode",qEnvironmentVariableIsSet("CMAKE_INSTALL_MODE")}};
    const auto bytes=QJsonDocument(entry).toJson(QJsonDocument::Compact)+'\n';return file.write(bytes)==bytes.size();
}
int fakeTool(const QString &role,const QStringList &args){
    if(!record(role,args))return 98;
    if(role=="cmake"){
        if(args.contains("--install")){
            const auto stage=after(args,"--prefix");const auto bin=QDir(stage).filePath("bin");
            if(!QDir().mkpath(bin)||!QFile::copy(QCoreApplication::applicationFilePath(),QDir(bin).filePath("desktop-monitor-manage")))return 97;
            return 0;
        }
        if(args.contains("--build"))return configured("DM_MOCK_BUILD_CODE");
        if(!QDir().mkpath(after(args,"-B")))return 96;
        return configured("DM_MOCK_CONFIGURE_CODE");
    }
    if(role!="desktop-monitor-manage")return 95;
    const QString command=args.value(0);
    if(command=="--help"){
        const auto flavor=qEnvironmentVariable("DM_MOCK_MANAGER_FLAVOR","universal");
        QString help="install uninstall";
        if(flavor=="universal")help+=" taskbar-plan activate-taskbar revert-taskbar revert-plasma revert-gnome";
        if(flavor=="plasma"||flavor=="both")help+=" plasma-plan activate-plasma revert-plasma";
        if(flavor=="gnome"||flavor=="both")help+=" gnome-plan activate-gnome revert-gnome";
        QTextStream(stdout)<<help<<Qt::endl;return configured("DM_MOCK_HELP_CODE");
    }
    if(command=="install")return configured("DM_MOCK_INSTALL_CODE");
    if(command=="taskbar-plan"){
        const int code=configured("DM_MOCK_PLAN_CODE");QTextStream(stdout)<<"{\"supported\":"<<(code==0?"true":"false")<<"}"<<Qt::endl;return code;
    }
    if(command=="activate-taskbar"){
        const int code=configured("DM_MOCK_ACTIVATE_CODE");QTextStream(stdout)<<"{\"pendingLogin\":"<<(code==4?"true":"false")<<"}"<<Qt::endl;return code;
    }
    if(command=="revert-taskbar"||command=="revert-plasma"||command=="revert-gnome")return configured("DM_MOCK_REVERT_CODE");
    if(command=="uninstall")return configured("DM_MOCK_UNINSTALL_CODE");
    return 94;
}
struct Run {int code=-1;bool normal=false;QByteArray output;};
struct Fixture{
    QTemporaryDir root{QCoreApplication::applicationDirPath()+"/script-dispatch-XXXXXX"};
    QString tools,build,prefix,data,config,log;
    QProcessEnvironment environment=QProcessEnvironment::systemEnvironment();
    bool setup(){
        if(!root.isValid())return false;
        tools=root.filePath("tools");build=root.filePath("build Ω space");prefix=root.filePath("user Ω space % \" '$=\\/prefix");
        data=root.filePath("user data");config=root.filePath("user config");log=root.filePath("calls.jsonl");
        if(!QDir().mkpath(tools))return false;
        for(const auto &tool:{QStringLiteral("cmake"),QStringLiteral("ninja"),QStringLiteral("c++")})
            if(!QFile::link(QCoreApplication::applicationFilePath(),QDir(tools).filePath(tool)))return false;
        environment.insert("PATH",tools+QLatin1Char(':')+environment.value("PATH"));
        for(const auto &name:{QStringLiteral("DM_LAYER_SHELL"),QStringLiteral("DM_BUILD_JOBS"),QStringLiteral("XDG_CURRENT_DESKTOP"),QStringLiteral("XDG_SESSION_TYPE")})environment.remove(name);
        for(const auto &name:environment.keys())if(name.startsWith("DM_MOCK_"))environment.remove(name);
        environment.insert("DM_SCRIPT_LOG",log);environment.insert("DESTDIR",root.filePath("unused-destdir"));environment.insert("CMAKE_INSTALL_MODE","COPY");
        return true;
    }
    QStringList roots()const{return {"--prefix",prefix,"--data-home",data,"--config-home",config};}
    Run run(const QString &script,const QStringList &extra={}){
        QProcess process;process.setProcessEnvironment(environment);process.setProcessChannelMode(QProcess::MergedChannels);
        auto args=QStringList{QStringLiteral(MONITOR_SOURCE_DIR "/scripts/")+script};args.append(roots());args.append(extra);
        process.start(QStandardPaths::findExecutable("bash"),args);Run result;
        if(!process.waitForStarted(1500))return result;
        if(!process.waitForFinished(15000)){process.kill();process.waitForFinished(1500);result.output=process.readAll();return result;}
        result.code=process.exitCode();result.normal=process.exitStatus()==QProcess::NormalExit;result.output=process.readAll();return result;
    }
    QList<QJsonObject> calls()const{
        QFile file(log);QList<QJsonObject> result;if(!file.open(QIODevice::ReadOnly))return result;
        for(const auto &line:file.readAll().split('\n'))if(!line.isEmpty())result.append(QJsonDocument::fromJson(line).object());return result;
    }
    QStringList commands()const{
        QStringList result;for(const auto &entry:calls())if(entry.value("role")=="desktop-monitor-manage"){
            const auto command=entry.value("args").toArray().at(0).toString();if(command!="--help")result.append(command);
        }return result;
    }
    bool installManager(){
        const QString bin=QDir(prefix).filePath("bin");return QDir().mkpath(bin)&&QFile::copy(QCoreApplication::applicationFilePath(),QDir(bin).filePath("desktop-monitor-manage"));
    }
};
}
class ScriptDispatchTest final:public QObject{
    Q_OBJECT
private slots:
    void init(){QTest::failOnWarning(QRegularExpression(QStringLiteral(".*")));}
    void installerChoosesAnExplicitBackend_data(){
        QTest::addColumn<QString>("desktop");QTest::addColumn<QString>("session");
        QTest::addColumn<bool>("overrideSet");QTest::addColumn<QString>("overrideValue");QTest::addColumn<QString>("expected");
        QTest::newRow("kde-wayland")<<QStringLiteral("KDE")<<QStringLiteral("wayland")<<false<<QString()<<QStringLiteral("ON");
        QTest::newRow("plasma-casefold-token")<<QStringLiteral("other:PlAsMa:extra")<<QStringLiteral("Wayland")<<false<<QString()<<QStringLiteral("ON");
        QTest::newRow("gnome-wayland")<<QStringLiteral("ubuntu:GNOME")<<QStringLiteral("wayland")<<false<<QString()<<QStringLiteral("OFF");
        QTest::newRow("gnome-x11")<<QStringLiteral("GNOME")<<QStringLiteral("x11")<<false<<QString()<<QStringLiteral("OFF");
        QTest::newRow("headless")<<QString()<<QString()<<false<<QString()<<QStringLiteral("AUTO");
        QTest::newRow("kde-x11")<<QStringLiteral("KDE")<<QStringLiteral("x11")<<false<<QString()<<QStringLiteral("AUTO");
        QTest::newRow("false-kde-token")<<QStringLiteral("NotKDE")<<QStringLiteral("wayland")<<false<<QString()<<QStringLiteral("AUTO");
        QTest::newRow("false-gnome-token")<<QStringLiteral("GNOMElike")<<QStringLiteral("wayland")<<false<<QString()<<QStringLiteral("AUTO");
        QTest::newRow("override-auto")<<QStringLiteral("KDE")<<QStringLiteral("wayland")<<true<<QStringLiteral("auto")<<QStringLiteral("AUTO");
        QTest::newRow("override-on")<<QStringLiteral("GNOME")<<QStringLiteral("wayland")<<true<<QStringLiteral("oN")<<QStringLiteral("ON");
        QTest::newRow("override-off")<<QStringLiteral("KDE")<<QStringLiteral("wayland")<<true<<QStringLiteral("OfF")<<QStringLiteral("OFF");
    }
    void installerChoosesAnExplicitBackend(){
        QFETCH(QString,desktop);QFETCH(QString,session);QFETCH(bool,overrideSet);QFETCH(QString,overrideValue);QFETCH(QString,expected);
        Fixture f;QVERIFY(f.setup());
        f.environment.insert("XDG_CURRENT_DESKTOP",desktop);f.environment.insert("XDG_SESSION_TYPE",session);
        if(overrideSet)f.environment.insert("DM_LAYER_SHELL",overrideValue);
        QVERIFY(QDir().mkpath(f.build));QFile cache(QDir(f.build).filePath("CMakeCache.txt"));
        const QByteArray stale="DM_LAYER_SHELL:STRING="+QByteArray(expected=="OFF"?"ON":"OFF")+'\n';
        QVERIFY(cache.open(QIODevice::WriteOnly));QCOMPARE(cache.write(stale),stale.size());cache.close();
        const auto run=f.run("install.sh",{"--build-dir",f.build,"--no-taskbar"});
        QVERIFY2(run.normal,run.output.constData());QCOMPARE(run.code,0);QCOMPARE(f.commands(),QStringList{"install"});
        int configurations=0;
        for(const auto &entry:f.calls())if(entry.value("role")=="cmake"){
            QStringList args;for(const auto &value:entry.value("args").toArray())args.append(value.toString());
            if(!args.contains("-S"))continue;
            ++configurations;QCOMPARE(after(args,"-B"),f.build);
            QStringList choices;for(const auto &arg:args)if(arg.startsWith("-DDM_LAYER_SHELL="))choices.append(arg);
            QCOMPARE(choices,QStringList{"-DDM_LAYER_SHELL="+expected});
        }
        QCOMPARE(configurations,1);
    }
    void invalidBackendRefusesBeforeAnyTool_data(){
        QTest::addColumn<QString>("value");
        QTest::newRow("empty")<<QString();QTest::newRow("unknown")<<QStringLiteral("yes");
        QTest::newRow("whitespace")<<QStringLiteral(" ON ");QTest::newRow("cmake-injection")<<QStringLiteral("ON;-DBUILD_TESTING=ON");
    }
    void invalidBackendRefusesBeforeAnyTool(){
        QFETCH(QString,value);Fixture f;QVERIFY(f.setup());f.environment.insert("DM_LAYER_SHELL",value);
        const auto run=f.run("install.sh",{"--build-dir",f.build,"--no-taskbar"});
        QVERIFY2(run.normal,run.output.constData());QCOMPARE(run.code,1);QVERIFY(run.output.contains("DM_LAYER_SHELL"));
        QVERIFY(f.calls().isEmpty());QVERIFY(!QFileInfo::exists(f.build));
    }
    void installDispatchAndAcceptedPendingLogin_data(){
        QTest::addColumn<int>("plan");QTest::addColumn<int>("activation");QTest::addColumn<int>("install");QTest::addColumn<bool>("optOut");QTest::addColumn<int>("exitCode");QTest::addColumn<QStringList>("commands");
        const QStringList all{"install","taskbar-plan","activate-taskbar"},planned{"install","taskbar-plan"},files{"install"};
        QTest::newRow("ready")<<0<<0<<0<<false<<0<<all;
        QTest::newRow("pending-login-is-accepted")<<0<<4<<0<<false<<0<<all;
        QTest::newRow("unsupported-keeps-file-install")<<3<<9<<0<<false<<0<<planned;
        QTest::newRow("plan-error-propagates")<<7<<9<<0<<false<<7<<planned;
        QTest::newRow("activation-error-propagates")<<0<<9<<0<<false<<9<<all;
        QTest::newRow("activation-exit3-is-not-swallowed")<<0<<3<<0<<false<<3<<all;
        QTest::newRow("install-error-prevents-plan")<<0<<0<<6<<false<<6<<files;
        QTest::newRow("opt-out-prevents-all-activation")<<7<<9<<0<<true<<0<<files;
    }
    void installDispatchAndAcceptedPendingLogin(){
        QFETCH(int,plan);QFETCH(int,activation);QFETCH(int,install);QFETCH(bool,optOut);QFETCH(int,exitCode);QFETCH(QStringList,commands);
        Fixture f;QVERIFY(f.setup());f.environment.insert("DM_MOCK_PLAN_CODE",QString::number(plan));f.environment.insert("DM_MOCK_ACTIVATE_CODE",QString::number(activation));f.environment.insert("DM_MOCK_INSTALL_CODE",QString::number(install));
        QStringList extra{"--build-dir",f.build,"--jobs","2"};if(optOut)extra.append("--no-taskbar");
        const auto run=f.run("install.sh",extra);QVERIFY2(run.normal,run.output.constData());QCOMPARE(run.code,exitCode);QCOMPARE(f.commands(),commands);
        if(activation==4)QVERIFY(run.output.contains("Installation is complete")&&run.output.contains("log out and sign in"));
        for(const auto &entry:f.calls()){
            const auto args=entry.value("args").toArray();QStringList values;for(const auto &value:args)values.append(value.toString());
            if(entry.value("role")=="desktop-monitor-manage"){
                QCOMPARE(after(values,"--prefix"),f.prefix);QCOMPARE(after(values,"--data-home"),f.data);QCOMPARE(after(values,"--config-home"),f.config);
                if(values.value(0)=="install")QVERIFY(after(values,"--from").startsWith(f.build+"/.install-stage-"));
            }
            if(entry.value("role")=="cmake"&&values.contains("--install"))QVERIFY(!entry.value("destdir").toBool()&&!entry.value("installMode").toBool());
        }
        QVERIFY(QDir(f.build).entryList({".install-stage-*"},QDir::Dirs|QDir::Hidden|QDir::NoDotAndDotDot).isEmpty());
        QVERIFY(!QFileInfo::exists(f.root.filePath("unused-destdir")));
    }
    void uninstallRestoresThroughTheAvailableManagerApi_data(){
        QTest::addColumn<QString>("flavor");QTest::addColumn<int>("revert");QTest::addColumn<int>("exitCode");QTest::addColumn<QStringList>("commands");
        QTest::newRow("universal")<<QStringLiteral("universal")<<0<<0<<QStringList{"revert-taskbar","uninstall"};
        QTest::newRow("old-plasma")<<QStringLiteral("plasma")<<0<<0<<QStringList{"revert-plasma","uninstall"};
        QTest::newRow("old-gnome")<<QStringLiteral("gnome")<<0<<0<<QStringList{"revert-gnome","uninstall"};
        QTest::newRow("old-desktop-specific")<<QStringLiteral("both")<<0<<0<<QStringList{"revert-gnome","revert-plasma","uninstall"};
        QTest::newRow("old-file-only")<<QStringLiteral("file-only")<<0<<0<<QStringList{"uninstall"};
        QTest::newRow("universal-recovery-failure")<<QStringLiteral("universal")<<9<<9<<QStringList{"revert-taskbar"};
        QTest::newRow("legacy-recovery-failure")<<QStringLiteral("plasma")<<8<<8<<QStringList{"revert-plasma"};
    }
    void uninstallRestoresThroughTheAvailableManagerApi(){
        QFETCH(QString,flavor);QFETCH(int,revert);QFETCH(int,exitCode);QFETCH(QStringList,commands);
        Fixture f;QVERIFY(f.setup());QVERIFY(f.installManager());f.environment.insert("DM_MOCK_MANAGER_FLAVOR",flavor);f.environment.insert("DM_MOCK_REVERT_CODE",QString::number(revert));
        const auto run=f.run("uninstall.sh");QVERIFY2(run.normal,run.output.constData());QCOMPARE(run.code,exitCode);QCOMPARE(f.commands(),commands);
        for(const auto &entry:f.calls())if(entry.value("role")=="desktop-monitor-manage"){
            QStringList values;for(const auto &value:entry.value("args").toArray())values.append(value.toString());if(values.value(0)=="--help")continue;
            QCOMPARE(values.mid(1),f.roots());
        }
    }
};
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);const auto args=app.arguments();const QString role=QFileInfo(QString::fromLocal8Bit(argv[0])).fileName();
    if(role=="cmake"||role=="ninja"||role=="c++"||role=="desktop-monitor-manage")return fakeTool(role,args.mid(1));
    ScriptDispatchTest test;return QTest::qExec(&test,argc,argv);
}
#include "script_dispatch.moc"
