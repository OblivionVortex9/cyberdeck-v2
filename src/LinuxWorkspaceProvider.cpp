#include "LinuxWorkspaceProvider.h"
#include "WorkspaceProbe.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QProcess>
#include <QTimer>

#include <algorithm>
#include <limits>
#include <utility>

namespace {
WorkspaceSnapshot failure(const QString &reason)
{
    WorkspaceSnapshot snapshot;
    snapshot.userDetail = snapshot.deviceDetail = snapshot.uptimeDetail = reason;
    return snapshot;
}

WorkspaceSnapshot readProbe(const QString &executable)
{
    constexpr int timeoutMs = 2000;
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    QElapsedTimer deadline;
    deadline.start();
    const auto stop = [&] {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
        }
    };
    process.start(executable, QStringList(), QIODevice::ReadOnly);
    if (!process.waitForStarted(timeoutMs)) {
        stop(); return failure(QStringLiteral("Workspace probe could not start"));
    }
    QByteArray output;
    QString error;
    const auto read = [&] {
        if (process.bytesAvailable() > WorkspaceProbe::outputLimit - output.size()) {
            error = QStringLiteral("Workspace probe output exceeds the supported limit"); return;
        }
        output += process.read(WorkspaceProbe::outputLimit - output.size() + 1);
        if (output.size() > WorkspaceProbe::outputLimit) error = QStringLiteral("Workspace probe output exceeds the supported limit");
    };
    while (process.state() != QProcess::NotRunning && error.isEmpty()) {
        read();
        if (!error.isEmpty()) break;
        const qint64 remaining = timeoutMs - deadline.elapsed();
        if (remaining <= 0) { error = QStringLiteral("Workspace probe timed out"); break; }
        process.waitForReadyRead(static_cast<int>(std::min<qint64>(50, remaining)));
    }
    if (!error.isEmpty()) { stop(); return failure(error); }
    read();
    if (!error.isEmpty()) return failure(error);
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return failure(QStringLiteral("Workspace probe failed"));
    WorkspaceSnapshot snapshot;
    if (!WorkspaceProbe::decode(output, snapshot, error)) return failure(error);
    return snapshot;
}
}

LinuxWorkspaceProvider::LinuxWorkspaceProvider(int intervalMs, QObject *parent, Reader reader, QString probeExecutable)
    : QObject(parent), m_intervalMs(std::max(1, intervalMs)), m_reader(std::move(reader)), m_probeExecutable(std::move(probeExecutable))
{
}

void LinuxWorkspaceProvider::start()
{
    if (m_timer && m_timer->isActive()) return;
    if (!m_timer) {
        m_timer = new QTimer(this);
        m_timer->setInterval(m_intervalMs);
        connect(m_timer, &QTimer::timeout, this, &LinuxWorkspaceProvider::sampleNow);
    }
    sampleNow();
    m_timer->start();
}

void LinuxWorkspaceProvider::stop() { if (m_timer) m_timer->stop(); }

void LinuxWorkspaceProvider::sampleNow()
{
    if (m_sequence == std::numeric_limits<quint64>::max()) { stop(); return; }
    const QString executable = m_probeExecutable.isEmpty()
        ? QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("desktop-monitor-workspace-probe"))
        : m_probeExecutable;
    auto snapshot = m_reader ? m_reader() : readProbe(executable);
    snapshot.sequence = ++m_sequence;
    snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
    emit snapshotReady(snapshot);
}
