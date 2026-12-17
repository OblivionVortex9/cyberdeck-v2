#include "DesktopControl.h"
#include "DesktopPolicy.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>
#include <QTextStream>
#include <QTimer>

#include <array>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

Q_DECLARE_METATYPE(DesktopPolicy::Facts)

namespace {
class Descriptor final {
public:
    explicit Descriptor(int value = -1) : value(value) {}
    ~Descriptor() { if (value >= 0) ::close(value); }
    Descriptor(const Descriptor &) = delete;
    Descriptor &operator=(const Descriptor &) = delete;
    int value;
};

class RuntimeArea final {
public:
    // Unix socket names are limited in length; a short, private /tmp directory
    // also works when CTest's build directory is deeply nested.
    RuntimeArea() : root(QStringLiteral("/tmp/cdv2-test-XXXXXX"))
    {
        runtime = QDir(root.path()).filePath(QStringLiteral("runtime"));
        cache = QDir(root.path()).filePath(QStringLiteral("cache"));
        valid = root.isValid() && QDir().mkpath(runtime)
            && QFile::setPermissions(runtime, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    QTemporaryDir root;
    QString runtime;
    QString cache;
    bool valid = false;
};

class RuntimeEnvironment final {
public:
    explicit RuntimeEnvironment(const RuntimeArea &area)
        : runtimeExisted(qEnvironmentVariableIsSet("XDG_RUNTIME_DIR")),
          cacheExisted(qEnvironmentVariableIsSet("XDG_CACHE_HOME")),
          runtimeBefore(qgetenv("XDG_RUNTIME_DIR")), cacheBefore(qgetenv("XDG_CACHE_HOME"))
    {
        qputenv("XDG_RUNTIME_DIR", area.runtime.toUtf8());
        qputenv("XDG_CACHE_HOME", area.cache.toUtf8());
    }
    ~RuntimeEnvironment()
    {
        if (runtimeExisted) qputenv("XDG_RUNTIME_DIR", runtimeBefore); else qunsetenv("XDG_RUNTIME_DIR");
        if (cacheExisted) qputenv("XDG_CACHE_HOME", cacheBefore); else qunsetenv("XDG_CACHE_HOME");
    }
private:
    bool runtimeExisted;
    bool cacheExisted;
    QByteArray runtimeBefore;
    QByteArray cacheBefore;
};

QProcessEnvironment fixtureEnvironment(const RuntimeArea &area, const QString &mode)
{
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("XDG_RUNTIME_DIR"), area.runtime);
    environment.insert(QStringLiteral("XDG_CACHE_HOME"), area.cache);
    environment.insert(QStringLiteral("DM_DESKTOP_TEST_MODE"), mode);
    environment.remove(QStringLiteral("DISPLAY"));
    environment.remove(QStringLiteral("WAYLAND_DISPLAY"));
    return environment;
}

class ServerFixture final {
public:
    ~ServerFixture()
    {
        if (process.state() != QProcess::NotRunning) {
            process.terminate();
            if (!process.waitForFinished(1000)) {
                process.kill(); process.waitForFinished(1000);
            }
        }
    }
    bool start(const RuntimeArea &area)
    {
        process.setProcessEnvironment(fixtureEnvironment(area, QStringLiteral("serve")));
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(QCoreApplication::applicationFilePath(), {});
        if (!process.waitForStarted(1500)) return false;
        for (int attempt = 0; attempt < 10 && !output.contains('\n'); ++attempt) {
            output += process.readAll();
            if (!output.contains('\n')) process.waitForReadyRead(200);
        }
        output += process.readAll();
        return output.startsWith("READY\n") && process.state() != QProcess::NotRunning;
    }
    QProcess process;
    QByteArray output;
};

struct ProbeResult { bool finished = false; int code = -1; QJsonObject json; QByteArray output; };
ProbeResult probeListen(const RuntimeArea &area)
{
    QProcess process;
    process.setProcessEnvironment(fixtureEnvironment(area, QStringLiteral("probe")));
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(QCoreApplication::applicationFilePath(), {});
    const bool started = process.waitForStarted(1500);
    ProbeResult result;
    result.finished = started && process.waitForFinished(2500);
    if (!result.finished) { process.kill(); process.waitForFinished(1000); }
    result.code = process.exitCode();
    result.output = process.readAll();
    result.json = QJsonDocument::fromJson(result.output.trimmed()).object();
    return result;
}

bool writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}
QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}
}

class DesktopTest final : public QObject {
    Q_OBJECT
private:
    void stopFixture(ServerFixture &fixture)
    {
        QString error;
        const auto response = DesktopControl::request("stop", error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(response.value(QStringLiteral("stopping")).toBool());
        QVERIFY(fixture.process.state() == QProcess::NotRunning || fixture.process.waitForFinished(2000));
        QCOMPARE(fixture.process.exitStatus(), QProcess::NormalExit);
        QCOMPARE(fixture.process.exitCode(), 0);
    }
private slots:
    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }

    void nativeBackendSelection_data()
    {
        QTest::addColumn<DesktopPolicy::Facts>("facts");
        QTest::addColumn<int>("expected");
        using Backend = DesktopPolicy::Backend;
        const auto row = [](const char *name, DesktopPolicy::Facts facts, Backend expected) {
            QTest::newRow(name) << facts << int(expected);
        };
        row("no-session", {}, Backend::Unsupported);
        row("x11-native-desktop", {false,true,false,false,false,false}, Backend::X11Desktop);
        row("gnome-x11-native-desktop", {false,true,true,false,false,false}, Backend::X11Desktop);
        row("wayland-unavailable", {true,false,false,false,false,false}, Backend::Unsupported);
        row("wayland-not-compiled", {true,false,false,true,false,false}, Backend::Unsupported);
        row("compiled-without-protocol", {true,false,false,false,true,false}, Backend::Unsupported);
        row("native-layer-shell", {true,false,false,true,true,false}, Backend::LayerShell);
        row("wayland-must-not-fall-back-to-x11", {true,true,false,false,true,false}, Backend::Unsupported);
        row("layer-shell-precedes-x11", {true,true,false,true,true,false}, Backend::LayerShell);
        row("gnome-needs-bridge", {true,false,true,false,false,false}, Backend::GnomeBridge);
        row("gnome-not-an-unmanaged-layer-shell-client", {true,true,true,true,true,false}, Backend::GnomeBridge);
        row("trusted-gnome-renderer", {true,false,true,false,false,true}, Backend::GnomeClient);
        row("trusted-renderer-does-not-depend-on-desktop-label", {true,true,false,true,true,true}, Backend::GnomeClient);
        row("trusted-flag-without-wayland", {false,false,true,true,true,true}, Backend::Unsupported);
        row("compiled-support-does-not-create-session", {false,false,false,true,true,false}, Backend::Unsupported);
    }
    void nativeBackendSelection()
    {
        QFETCH(DesktopPolicy::Facts, facts);
        QFETCH(int, expected);
        const auto selected = DesktopPolicy::select(facts);
        QCOMPARE(int(selected.backend), expected);
        QVERIFY(!selected.reason.isEmpty());
        const QStringList supportedNames{QStringLiteral("wayland-layer-shell"), QStringLiteral("gnome-shell-bridge"),
            QStringLiteral("gnome-shell-client"), QStringLiteral("x11-desktop"), QStringLiteral("unsupported")};
        QVERIFY(supportedNames.contains(DesktopPolicy::name(selected.backend)));
        // Neither an XWayland display nor compiled support authorizes an
        // ordinary application window when the native adapter is unavailable.
        if (facts.wayland && !facts.gnome && !facts.trustedGnomeClient
            && (!facts.layerShellAvailable || !facts.layerShellCompiled))
            QCOMPARE(selected.backend, DesktopPolicy::Backend::Unsupported);
    }

    void gnomeIdentityIsAnExactDesktopToken()
    {
        QVERIFY(DesktopPolicy::isGnomeDesktop(QStringLiteral("GNOME")));
        QVERIFY(DesktopPolicy::isGnomeDesktop(QStringLiteral("ubuntu:GNOME")));
        QVERIFY(DesktopPolicy::isGnomeDesktop(QStringLiteral("gnome:GNOME-Classic")));
        QVERIFY(!DesktopPolicy::isGnomeDesktop(QStringLiteral("KDE")));
        QVERIFY(!DesktopPolicy::isGnomeDesktop(QStringLiteral("notGNOME")));
        QVERIFY(!DesktopPolicy::isGnomeDesktop({}));
    }

    void privateWaylandDescriptorRejectsInvalidTransports()
    {
        for (const auto &value : {QByteArray(), QByteArray("not-an-fd"), QByteArray("-1"), QByteArray("0"),
                 QByteArray("1"), QByteArray("2"), QByteArray("999999999999999999999")})
            QVERIFY2(!DesktopPolicy::validPrivateWaylandSocket(value), value.constData());
        int pair[2]; QVERIFY(::socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
        Descriptor first(pair[0]), second(pair[1]);
        QVERIFY(DesktopPolicy::validPrivateWaylandSocket(QByteArray::number(first.value)));
        const int closed = ::fcntl(first.value, F_DUPFD_CLOEXEC, 3);
        QVERIFY(closed >= 3); QVERIFY(::close(closed) == 0);
        QVERIFY(!DesktopPolicy::validPrivateWaylandSocket(QByteArray::number(closed)));
        RuntimeArea area; QVERIFY(area.valid);
        const QString path = QDir(area.root.path()).filePath(QStringLiteral("not-a-socket"));
        QVERIFY(writeFile(path, "ordinary file\n"));
        QFile file(path); QVERIFY(file.open(QIODevice::ReadOnly));
        QVERIFY(!DesktopPolicy::validPrivateWaylandSocket(QByteArray::number(file.handle())));
        int pipePair[2]; QVERIFY(::pipe(pipePair) == 0);
        Descriptor pipeRead(pipePair[0]), pipeWrite(pipePair[1]);
        QVERIFY(!DesktopPolicy::validPrivateWaylandSocket(QByteArray::number(pipeRead.value)));
        int datagramPair[2]; QVERIFY(::socketpair(AF_UNIX, SOCK_DGRAM, 0, datagramPair) == 0);
        Descriptor datagramFirst(datagramPair[0]), datagramSecond(datagramPair[1]);
        QVERIFY(!DesktopPolicy::validPrivateWaylandSocket(QByteArray::number(datagramFirst.value)));
        Descriptor internet(::socket(AF_INET, SOCK_STREAM, 0));
        QVERIFY(internet.value >= 3);
        QVERIFY(!DesktopPolicy::validPrivateWaylandSocket(QByteArray::number(internet.value)));
    }

    void perUserStatusAndStopLeaveNoServerOrLock()
    {
        RuntimeArea area; QVERIFY(area.valid);
        RuntimeEnvironment environment(area);
        ServerFixture fixture; QVERIFY2(fixture.start(area), fixture.output.constData());
        const QString socket = DesktopControl::socketPath();
        QCOMPARE(QFileInfo(socket).absolutePath(), area.runtime);
        QVERIFY(QFileInfo::exists(socket));
        const auto unsafe = QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup
            | QFile::ReadOther | QFile::WriteOther | QFile::ExeOther;
        QVERIFY((QFileInfo(socket).permissions() & unsafe) == 0);
        QString error;
        const auto response = DesktopControl::request("status", error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(response.value(QStringLiteral("running")).toBool());
        QVERIFY(response.value(QStringLiteral("fixture")).toBool());
        stopFixture(fixture);
        QVERIFY(!QFileInfo::exists(socket));
        QVERIFY(!QFileInfo::exists(socket + QStringLiteral(".lock")));
        error.clear();
        QVERIFY(DesktopControl::request("status", error).isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void duplicateInstanceCannotTakeOverAnExistingUserServer()
    {
        RuntimeArea area; QVERIFY(area.valid); RuntimeEnvironment environment(area);
        ServerFixture fixture; QVERIFY2(fixture.start(area), fixture.output.constData());
        const auto duplicate = probeListen(area);
        QVERIFY2(duplicate.finished && duplicate.code != 0, duplicate.output.constData());
        QVERIFY(!duplicate.json.value(QStringLiteral("listening")).toBool());
        QVERIFY(!duplicate.json.value(QStringLiteral("error")).toString().isEmpty());
        QString error; QVERIFY(DesktopControl::request("status", error).value(QStringLiteral("fixture")).toBool());
        QVERIFY(error.isEmpty()); stopFixture(fixture);
    }

    void malformedCommandsCannotStopOrReconfigureTheServer()
    {
        RuntimeArea area; QVERIFY(area.valid); RuntimeEnvironment environment(area);
        ServerFixture fixture; QVERIFY2(fixture.start(area), fixture.output.constData());
        QString error;
        const auto unknown = DesktopControl::request("replace-settings", error);
        QVERIFY(error.isEmpty()); QVERIFY(unknown.contains(QStringLiteral("error")));
        const auto multiple = DesktopControl::request("status\nstop", error);
        QVERIFY(error.isEmpty()); QVERIFY(multiple.contains(QStringLiteral("error")));
        const auto oversized = DesktopControl::request(QByteArray(129, 'x'), error);
        QVERIFY(oversized.isEmpty()); QVERIFY(!error.isEmpty());
        error.clear();
        QVERIFY(DesktopControl::request("status", error).value(QStringLiteral("running")).toBool());
        QVERIFY(error.isEmpty()); stopFixture(fixture);
    }

    void fragmentedStatusCommandUsesTheSameProtocol()
    {
        RuntimeArea area; QVERIFY(area.valid); RuntimeEnvironment environment(area);
        ServerFixture fixture; QVERIFY2(fixture.start(area), fixture.output.constData());
        QLocalSocket client; client.connectToServer(DesktopControl::socketPath());
        QVERIFY(client.waitForConnected(1000));
        QCOMPARE(client.write("sta"), qint64(3));
        QVERIFY(client.bytesToWrite() == 0 || client.waitForBytesWritten(1000));
        QTest::qWait(30);
        QCOMPARE(client.bytesAvailable(), qint64(0));
        QCOMPARE(client.write("tus\n"), qint64(4));
        QVERIFY(client.bytesToWrite() == 0 || client.waitForBytesWritten(1000));
        QVERIFY(client.bytesAvailable() > 0 || client.waitForReadyRead(1000));
        QByteArray response = client.readAll();
        while (!response.contains('\n') && client.waitForReadyRead(1000)) response += client.readAll();
        QVERIFY(QJsonDocument::fromJson(response.trimmed()).object().value(QStringLiteral("fixture")).toBool());
        client.disconnectFromServer(); stopFixture(fixture);
    }

    void nonPrivateRuntimeDirectoriesAreRejected_data()
    {
        QTest::addColumn<int>("extra");
        QTest::newRow("group-read") << int(QFile::ReadGroup);
        QTest::newRow("group-write") << int(QFile::WriteGroup);
        QTest::newRow("group-execute") << int(QFile::ExeGroup);
        QTest::newRow("other-read") << int(QFile::ReadOther);
        QTest::newRow("other-write") << int(QFile::WriteOther);
        QTest::newRow("other-execute") << int(QFile::ExeOther);
    }
    void nonPrivateRuntimeDirectoriesAreRejected()
    {
        QFETCH(int, extra);
        RuntimeArea area; QVERIFY(area.valid);
        QVERIFY(QFile::setPermissions(area.runtime, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
            | QFile::Permissions(extra)));
        const auto result = probeListen(area);
        QVERIFY2(result.finished && result.code != 0, result.output.constData());
        QVERIFY(!result.json.value(QStringLiteral("listening")).toBool());
        QVERIFY(!QFileInfo::exists(QDir(area.runtime).filePath(QStringLiteral("cyberdeck-v2.socket"))));
    }

    void symbolicLinksArePreservedAndRejected_data()
    {
        QTest::addColumn<QString>("which");
        QTest::newRow("runtime-directory") << QStringLiteral("runtime");
        QTest::newRow("socket") << QStringLiteral("socket");
        QTest::newRow("lock") << QStringLiteral("lock");
        QTest::newRow("broken-socket") << QStringLiteral("broken-socket");
        QTest::newRow("broken-lock") << QStringLiteral("broken-lock");
    }
    void symbolicLinksArePreservedAndRejected()
    {
        QFETCH(QString, which);
        RuntimeArea area; QVERIFY(area.valid); RuntimeEnvironment environment(area);
        const QString external = QDir(area.root.path()).filePath(QStringLiteral("external"));
        QString link;
        if (which == QStringLiteral("runtime")) {
            QVERIFY(QDir().mkpath(external)); QVERIFY(QDir().rmdir(area.runtime)); link = area.runtime;
        } else {
            if (!which.startsWith(QStringLiteral("broken"))) QVERIFY(writeFile(external, "unrelated data\n"));
            link = DesktopControl::socketPath();
            if (which.endsWith(QStringLiteral("lock"))) link += QStringLiteral(".lock");
        }
        QVERIFY(QFile::link(external, link));
        const auto result = probeListen(area);
        QVERIFY2(result.finished && result.code != 0, result.output.constData());
        QVERIFY(QFileInfo(link).isSymbolicLink());
        if (which == QStringLiteral("runtime")) QVERIFY(QDir(external).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
        else if (!which.startsWith(QStringLiteral("broken"))) QCOMPARE(readFile(external), QByteArray("unrelated data\n"));
    }

    void refusedControlEndpointIsDistinguishedFromAConnectedServer()
    {
        RuntimeArea area; QVERIFY(area.valid); RuntimeEnvironment environment(area);
        QString error; bool unavailable=false;
        QVERIFY(DesktopControl::request("status",error,&unavailable).isEmpty());
        QVERIFY(unavailable); QVERIFY(!error.isEmpty());
        ServerFixture fixture; QVERIFY(fixture.start(area));
        error.clear(); unavailable=true;
        const auto status=DesktopControl::request("status",error,&unavailable);
        QVERIFY(error.isEmpty()); QVERIFY(!unavailable); QVERIFY(status.value("running").toBool());
        fixture.process.kill(); QVERIFY(fixture.process.waitForFinished(2000));
        error.clear(); unavailable=false;
        QVERIFY(DesktopControl::request("status",error,&unavailable).isEmpty());
        QVERIFY(unavailable); QVERIFY(!error.isEmpty());
        QCOMPARE(readFile(DesktopControl::socketPath()),QByteArray());
    }

    void unrelatedRegularSocketPathFileIsNotRemoved()
    {
        RuntimeArea area; QVERIFY(area.valid); RuntimeEnvironment environment(area);
        const QString path = DesktopControl::socketPath();
        QVERIFY(writeFile(path, "unrelated local file\n"));
        const auto result = probeListen(area);
        QVERIFY2(result.finished && result.code != 0, result.output.constData());
        QCOMPARE(readFile(path), QByteArray("unrelated local file\n"));
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString mode = qEnvironmentVariable("DM_DESKTOP_TEST_MODE");
    if (!mode.isEmpty()) {
        DesktopControl control; QString error;
        const bool listening = control.listen([] { return QJsonObject{{QStringLiteral("running"), true},
            {QStringLiteral("fixture"), true}}; }, error);
        if (mode == QStringLiteral("probe")) {
            QTextStream(stdout) << QJsonDocument(QJsonObject{{QStringLiteral("listening"), listening},
                {QStringLiteral("error"), error}}).toJson(QJsonDocument::Compact) << Qt::endl;
            return listening ? 0 : 2;
        }
        if (!listening) { QTextStream(stdout) << "FAILED " << error << Qt::endl; return 2; }
        QTextStream(stdout) << "READY" << Qt::endl;
        QTimer::singleShot(10000, &app, [&app] { app.exit(95); });
        return app.exec();
    }
    DesktopTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "desktop.moc"
