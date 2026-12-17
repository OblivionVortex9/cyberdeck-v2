#include "LinuxGpuProvider.h"
#include "GpuProbe.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QProcess>
#include <QTimer>
#include <algorithm>
#include <limits>
#include <utility>

namespace {
GpuSnapshot collectProbe(const QString &program, const QString &root)
{
    GpuSnapshot snapshot;
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    QElapsedTimer duration;
    duration.start();
    process.start(program, {root}, QIODevice::ReadOnly);
    const auto kill = [&] { if (process.state() != QProcess::NotRunning) { process.kill(); process.waitForFinished(1000); } };
    if (!process.waitForStarted(2000)) { kill(); snapshot.error = QStringLiteral("GPU probe could not start"); return snapshot; }
    QByteArray bytes;
    while (process.state() != QProcess::NotRunning) {
        if (process.bytesAvailable() > GpuProbe::outputLimit - bytes.size()) { snapshot.error = QStringLiteral("GPU probe output exceeds the supported limit"); break; }
        bytes += process.read(GpuProbe::outputLimit - bytes.size() + 1);
        const auto remaining = 2000 - duration.elapsed();
        if (remaining <= 0) { snapshot.error = QStringLiteral("GPU probe timed out"); break; }
        process.waitForReadyRead(static_cast<int>(std::min<qint64>(50, remaining)));
    }
    if (!snapshot.error.isEmpty()) { kill(); return snapshot; }
    if (process.bytesAvailable() > GpuProbe::outputLimit - bytes.size()) { snapshot.error = QStringLiteral("GPU probe output exceeds the supported limit"); return snapshot; }
    bytes += process.read(GpuProbe::outputLimit - bytes.size() + 1);
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) { snapshot.error = QStringLiteral("GPU probe failed"); return snapshot; }
    QString error;
    if (!GpuProbe::decode(bytes, snapshot, error)) snapshot.error = error;
    return snapshot;
}
}
LinuxGpuProvider::LinuxGpuProvider(QString drmRoot, int intervalMs, QObject *parent, Reader reader, QString probeExecutable)
    : QObject(parent), m_drmRoot(std::move(drmRoot)), m_intervalMs(std::max(1, intervalMs)), m_reader(std::move(reader)), m_probeExecutable(std::move(probeExecutable)) {}
void LinuxGpuProvider::start()
{
    if (m_timer && m_timer->isActive()) return;
    if (!m_timer) { m_timer = new QTimer(this); m_timer->setInterval(m_intervalMs); connect(m_timer, &QTimer::timeout, this, &LinuxGpuProvider::sampleNow); }
    sampleNow();
    m_timer->start();
}
void LinuxGpuProvider::stop() { if (m_timer) m_timer->stop(); }
void LinuxGpuProvider::sampleNow()
{
    if (m_sequence == std::numeric_limits<quint64>::max()) { stop(); return; }
    const QString program = m_probeExecutable.isEmpty()
        ? QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("desktop-monitor-gpu-probe")) : m_probeExecutable;
    auto snapshot = m_reader ? m_reader() : collectProbe(program, m_drmRoot);
    snapshot.sequence = ++m_sequence;
    snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
    emit snapshotReady(snapshot);
}
