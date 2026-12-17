#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTest>

namespace {
struct Run {
    int code = -1;
    bool normal = false;
    QByteArray output;
    bool ok() const { return normal && code == 0; }
};

bool writeFile(const QString &path, const QByteArray &bytes)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

Run execute(const QString &program, const QStringList &args,
            const QProcessEnvironment &environment, const QString &workingDirectory)
{
    QProcess process;
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(workingDirectory);
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(program, args);
    Run result;
    if (!process.waitForStarted(1500)) { result.output = process.errorString().toUtf8(); return result; }
    if (!process.waitForFinished(8000)) {
        process.kill();
        process.waitForFinished(1500);
        result.output = process.readAll() + "\nTimed out";
        return result;
    }
    result.code = process.exitCode();
    result.normal = process.exitStatus() == QProcess::NormalExit;
    result.output = process.readAll();
    return result;
}

struct Fixture {
    QTemporaryDir root{QCoreApplication::applicationDirPath() + "/source-archive-XXXXXX"};
    QString repo, script, firstCommit, headCommit, error;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();

    Run git(const QStringList &arguments)
    {
        return execute(QStandardPaths::findExecutable("git"), arguments, environment, repo);
    }
    bool require(const Run &result)
    {
        if (!result.ok()) { error = QString::fromUtf8(result.output); return false; }
        return true;
    }
    bool setup()
    {
        if (!root.isValid()) { error = root.errorString(); return false; }
        repo = root.filePath("checkout Ω space");
        script = QDir(repo).filePath("scripts/source-archive.sh");
        // Test commits and config exist only in this newly created repository.
        // Ignore caller Git state without changing HOME or any global config.
        for (const auto &key : environment.keys()) if (key.startsWith("GIT_")) environment.remove(key);
        environment.insert("GIT_CONFIG_NOSYSTEM", "1");
        environment.insert("GIT_CONFIG_GLOBAL", "/dev/null");
        environment.insert("GIT_AUTHOR_DATE", "2001-02-03T04:05:06+00:00");
        environment.insert("GIT_COMMITTER_DATE", "2001-02-03T04:05:06+00:00");
        environment.insert("LC_ALL", "C.UTF-8");
        environment.remove("GZIP");
        if (!QDir().mkpath(QFileInfo(script).absolutePath())
            || !QDir().mkpath(root.filePath("outside"))
            || !QFile::copy(QStringLiteral(MONITOR_SOURCE_DIR "/scripts/source-archive.sh"), script)
            || !QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
                                             | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther)
            || !writeFile(QDir(repo).filePath(".gitignore"), "/build/\n")
            || !writeFile(QDir(repo).filePath("payload.txt"), "first committed payload\n")
            || !writeFile(QDir(repo).filePath("docs Ω/read me.txt"), "Unicode and spaces survive\n")
            || !writeFile(QDir(repo).filePath("tools/launch.sh"), "#!/bin/sh\nprintf 'fixture only\\n'\n")
            || !QFile::setPermissions(QDir(repo).filePath("tools/launch.sh"), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner
                                                                              | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther)) {
            error = "Cannot create isolated source fixture"; return false;
        }
        if (!require(git({"init", "--quiet"}))
            || !require(git({"config", "user.name", "Archive Fixture"}))
            || !require(git({"config", "user.email", "fixture@example.invalid"}))
            || !require(git({"add", "--all"}))
            || !require(git({"commit", "--quiet", "-m", "First archive fixture"}))) return false;
        firstCommit = QString::fromUtf8(git({"rev-parse", "HEAD"}).output).trimmed();
        if (!writeFile(QDir(repo).filePath("payload.txt"), "HEAD committed payload\n")
            || !writeFile(QDir(repo).filePath("head-only.txt"), "Only the second commit\n")
            || !require(git({"add", "--all"}))
            || !require(git({"commit", "--quiet", "-m", "Second archive fixture"}))) return false;
        headCommit = QString::fromUtf8(git({"rev-parse", "HEAD"}).output).trimmed();
        return firstCommit.size() == 40 && headCommit.size() == 40;
    }
    QString output(const QString &name = "source.tar.gz") const { return root.filePath("outside/" + name); }
    Run archive(const QString &outputPath, const QStringList &extra = {})
    {
        QStringList args{script, "--output", outputPath}; args.append(extra);
        return execute(QStandardPaths::findExecutable("bash"), args, environment, root.path());
    }
    Run tar(const QStringList &arguments)
    {
        return execute(QStandardPaths::findExecutable("tar"), arguments, environment, root.path());
    }
    QStringList expectedEntries(const QString &prefix, bool head) const
    {
        QStringList names{"", ".gitignore", "docs Ω/", "docs Ω/read me.txt", "payload.txt",
                          "scripts/", "scripts/source-archive.sh", "tools/", "tools/launch.sh"};
        if (head) names.append("head-only.txt");
        for (auto &name : names) name = prefix + '/' + name;
        names.sort();
        return names;
    }
};
}

class SourceArchiveTest final : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        for (const auto &name : {"bash", "git", "gzip", "tar", "realpath", "mktemp", "sha256sum"})
            QVERIFY2(!QStandardPaths::findExecutable(name).isEmpty(), qPrintable(QString("Required archive test tool is missing: %1").arg(name)));
    }
    void init() { QTest::failOnWarning(QRegularExpression(QStringLiteral(".*"))); }

    void defaultArchiveIsDeterministicAndExcludesIgnoredBuilds()
    {
        Fixture f; QVERIFY2(f.setup(), qPrintable(f.error));
        QVERIFY(writeFile(QDir(f.repo).filePath("build/private-cache.txt"), "never publish this cache\n"));
        QVERIFY(f.require(f.git({"config", "tar.umask", "0077"})));
        f.environment.insert("GZIP", "--this-must-not-reach-gzip");
        const auto first = f.archive(f.output("first.tar.gz"));
        QVERIFY2(first.ok(), first.output.constData());
        QVERIFY(f.require(f.git({"config", "tar.umask", "0000"})));
        f.environment.insert("GZIP", "-9v");
        const auto second = f.archive(f.output("second.tar.gz"));
        QVERIFY2(second.ok(), second.output.constData());
        const auto bytes = readFile(f.output("first.tar.gz"));
        QVERIFY(!bytes.isEmpty()); QCOMPARE(bytes, readFile(f.output("second.tar.gz")));
        f.environment.remove("GZIP"); // Inspect independently of the hostile archive-caller setting.
        const QString prefix = "cyberdeck-v2-" + f.headCommit.left(12);
        const auto listing = f.tar({"-tzf", f.output("first.tar.gz"), "--quoting-style=literal"});
        QVERIFY2(listing.ok(), listing.output.constData());
        auto entries = QString::fromUtf8(listing.output).split('\n', Qt::SkipEmptyParts); entries.sort();
        QCOMPARE(entries, f.expectedEntries(prefix, true));
        QVERIFY(first.output.contains(f.headCommit.toUtf8()));
        const QString extract = f.root.filePath("extracted"); QVERIFY(QDir().mkpath(extract));
        const auto extraction = f.tar({"-xzf", f.output("first.tar.gz"), "-C", extract});
        QVERIFY2(extraction.ok(), extraction.output.constData());
        QCOMPARE(readFile(QDir(extract).filePath(prefix + "/payload.txt")), QByteArray("HEAD committed payload\n"));
        QCOMPARE(readFile(QDir(extract).filePath(prefix + "/docs Ω/read me.txt")), QByteArray("Unicode and spaces survive\n"));
        const auto executable = QFileInfo(QDir(extract).filePath(prefix + "/tools/launch.sh")).permissions();
        QVERIFY(executable.testFlag(QFile::ExeOwner) && executable.testFlag(QFile::ExeGroup) && executable.testFlag(QFile::ExeOther));
        QVERIFY(!executable.testFlag(QFile::WriteGroup) && !executable.testFlag(QFile::WriteOther));
        const auto plain = QFileInfo(QDir(extract).filePath(prefix + "/payload.txt")).permissions();
        QVERIFY(!plain.testFlag(QFile::ExeOwner) && !plain.testFlag(QFile::WriteGroup) && !plain.testFlag(QFile::WriteOther));
        QVERIFY(QDir(f.root.filePath("outside")).entryList({".cyberdeck-source-*"}, QDir::Files | QDir::Hidden).isEmpty());
    }

    void selectedCommitAndCustomPrefixUseTheCommittedTree()
    {
        Fixture f; QVERIFY2(f.setup(), qPrintable(f.error));
        const auto result = f.archive(f.output(), {"--ref", f.firstCommit, "--prefix", "release-2.0_test"});
        QVERIFY2(result.ok(), result.output.constData());
        const auto listing = f.tar({"-tzf", f.output(), "--quoting-style=literal"});
        QVERIFY2(listing.ok(), listing.output.constData());
        auto entries = QString::fromUtf8(listing.output).split('\n', Qt::SkipEmptyParts); entries.sort();
        QCOMPARE(entries, f.expectedEntries("release-2.0_test", false));
        const auto content = f.tar({"-xOzf", f.output(), "release-2.0_test/payload.txt"});
        QVERIFY2(content.ok(), content.output.constData()); QCOMPARE(content.output, QByteArray("first committed payload\n"));
        QVERIFY(result.output.contains(f.firstCommit.toUtf8()));
    }

    void dirtyOrUnreadableIndexRefusesWithoutAnArtifact_data()
    {
        QTest::addColumn<QString>("kind");
        for (const auto &kind : {"tracked", "staged", "untracked", "corrupt-index"}) QTest::newRow(kind) << QString::fromLatin1(kind);
    }
    void dirtyOrUnreadableIndexRefusesWithoutAnArtifact()
    {
        QFETCH(QString, kind); Fixture f; QVERIFY2(f.setup(), qPrintable(f.error));
        if (kind == "untracked") QVERIFY(writeFile(QDir(f.repo).filePath("new-private.txt"), "not committed\n"));
        else if (kind == "corrupt-index") QVERIFY(writeFile(QDir(f.repo).filePath(".git/index"), "invalid index bytes\n"));
        else {
            QVERIFY(writeFile(QDir(f.repo).filePath("payload.txt"), "uncommitted edit\n"));
            if (kind == "staged") QVERIFY(f.require(f.git({"add", "payload.txt"})));
        }
        const auto result = f.archive(f.output());
        QVERIFY2(result.normal, result.output.constData()); QCOMPARE(result.code, 1);
        QVERIFY2(result.output.contains(kind == "corrupt-index" ? "Cannot verify" : "dirty"), result.output.constData());
        QVERIFY(!QFileInfo::exists(f.output()));
        QVERIFY(QDir(f.root.filePath("outside")).entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot).isEmpty());
    }

    void unsafeOutputIsRefusedWithoutOverwritingAnything_data()
    {
        QTest::addColumn<QString>("kind");
        for (const auto &kind : {"existing", "inside-checkout", "symlink-parent", "existing-symlink", "relative", "wrong-extension"})
            QTest::newRow(kind) << QString::fromLatin1(kind);
    }
    void unsafeOutputIsRefusedWithoutOverwritingAnything()
    {
        QFETCH(QString, kind); Fixture f; QVERIFY2(f.setup(), qPrintable(f.error));
        QString target = f.output();
        const QString sentinel = f.output("foreign.txt"); QVERIFY(writeFile(sentinel, "preserve foreign bytes\n"));
        if (kind == "existing") QVERIFY(writeFile(target, "preserve existing archive\n"));
        else if (kind == "inside-checkout") target = QDir(f.repo).filePath("new.tar.gz");
        else if (kind == "symlink-parent") {
            const auto link = f.root.filePath("outside/repo-link"); QVERIFY(QFile::link(f.repo, link)); target = QDir(link).filePath("new.tar.gz");
        } else if (kind == "existing-symlink") QVERIFY(QFile::link(sentinel, target));
        else if (kind == "relative") target = "relative.tar.gz";
        else if (kind == "wrong-extension") target = f.output("source.zip");
        const auto result = f.archive(target);
        QVERIFY2(result.normal, result.output.constData()); QCOMPARE(result.code, 1);
        QCOMPARE(readFile(sentinel), QByteArray("preserve foreign bytes\n"));
        if (kind == "existing") QCOMPARE(readFile(target), QByteArray("preserve existing archive\n"));
        else if (kind == "existing-symlink") QVERIFY(QFileInfo(target).isSymLink());
        else QVERIFY(!QFileInfo::exists(target));
        QVERIFY(!QFileInfo::exists(QDir(f.repo).filePath("new.tar.gz")));
    }

    void invalidRefAndPrefixRefuseWithoutAnArtifact_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::newRow("missing-ref") << QStringList{"--ref", "no-such-commit"};
        QTest::newRow("option-like-ref") << QStringList{"--ref", "--help"};
        QTest::newRow("traversal") << QStringList{"--prefix", "../escape"};
        QTest::newRow("nested") << QStringList{"--prefix", "nested/tree"};
        QTest::newRow("absolute") << QStringList{"--prefix", "/absolute"};
        QTest::newRow("dot") << QStringList{"--prefix", "."};
        QTest::newRow("empty") << QStringList{"--prefix", ""};
        QTest::newRow("control") << QStringList{"--prefix", "two\nlines"};
    }
    void invalidRefAndPrefixRefuseWithoutAnArtifact()
    {
        QFETCH(QStringList, arguments); Fixture f; QVERIFY2(f.setup(), qPrintable(f.error));
        const auto result = f.archive(f.output(), arguments);
        QVERIFY2(result.normal, result.output.constData()); QCOMPARE(result.code, 1); QVERIFY(!QFileInfo::exists(f.output()));
    }

    void extractedSourceCannotArchiveAContainingRepository()
    {
        Fixture f; QVERIFY2(f.setup(), qPrintable(f.error));
        const QString nested = QDir(f.repo).filePath("extracted-source/scripts/source-archive.sh");
        QVERIFY(writeFile(QDir(f.repo).filePath(".git/info/exclude"), "/extracted-source/\n"));
        QVERIFY(QDir().mkpath(QFileInfo(nested).absolutePath())); QVERIFY(QFile::copy(f.script, nested));
        const auto clean = f.git({"status", "--porcelain=v1", "--untracked-files=all"});
        QVERIFY2(clean.ok(), clean.output.constData()); QVERIFY(clean.output.isEmpty());
        const auto result = execute(QStandardPaths::findExecutable("bash"), {nested, "--output", f.output()}, f.environment, QFileInfo(nested).absolutePath());
        QVERIFY2(result.normal, result.output.constData()); QCOMPARE(result.code, 1);
        QVERIFY2(result.output.contains("containing repository"), result.output.constData()); QVERIFY(!QFileInfo::exists(f.output()));
    }
};

QTEST_GUILESS_MAIN(SourceArchiveTest)
#include "source_archive.moc"
