#include "LinuxSensorProvider.h"
#include "SensorProbe.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QProcess>
#include <QTimer>

#include <algorithm>
#include <limits>
#include <utility>

namespace {
SensorSnapshot query(const QString &executable, const QString &hwmonRoot, const QString &thermalRoot)
{
    SensorSnapshot result;
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    const auto stop = [&process] {
        if (process.state() != QProcess::NotRunning) { process.kill(); process.waitForFinished(1000); }
    };
    QElapsedTimer deadline;
    deadline.start();
    process.start(executable, {hwmonRoot, thermalRoot}, QIODevice::ReadOnly);
    if (!process.waitForStarted(2000)) {
        stop(); result.error = QStringLiteral("Sensor probe could not start"); return result;
    }
    QByteArray output;
    const auto read = [&] {
        const qint64 room = SensorProbe::outputLimit - output.size();
        if (process.bytesAvailable() > room) { result.error = QStringLiteral("Sensor probe output exceeds the supported limit"); return; }
        output += process.read(room + 1);
        if (output.size() > SensorProbe::outputLimit) result.error = QStringLiteral("Sensor probe output exceeds the supported limit");
    };
    while (process.state() != QProcess::NotRunning && result.error.isEmpty()) {
        read();
        if (!result.error.isEmpty()) break;
        const qint64 remaining = 2000 - deadline.elapsed();
        if (remaining <= 0) { result.error = QStringLiteral("Sensor probe timed out"); break; }
        process.waitForReadyRead(static_cast<int>(std::min<qint64>(50, remaining)));
    }
    if (!result.error.isEmpty()) { stop(); return result; }
    read();
    if (!result.error.isEmpty()) return result;
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        result.error = QStringLiteral("Sensor probe failed"); return result;
    }
    QString error;
    if (!SensorProbe::decode(output, result, error)) result.error = error;
    return result;
}
}

LinuxSensorProvider::LinuxSensorProvider(QString hwmonRoot, QString thermalRoot, int intervalMs,
                                         QObject *parent, QString probeExecutable)
    : QObject(parent), m_hwmonRoot(std::move(hwmonRoot)), m_thermalRoot(std::move(thermalRoot))
    , m_intervalMs(std::max(1, intervalMs)), m_probeExecutable(std::move(probeExecutable))
{
}

void LinuxSensorProvider::start()
{
    if (m_timer && m_timer->isActive()) return;
    if (!m_timer) {
        m_timer = new QTimer(this);
        m_timer->setInterval(m_intervalMs);
        connect(m_timer, &QTimer::timeout, this, &LinuxSensorProvider::sampleNow);
    }
    sampleNow();
    m_timer->start();
}

void LinuxSensorProvider::stop() { if (m_timer) m_timer->stop(); }

void LinuxSensorProvider::sampleNow()
{
    if (m_sequence == std::numeric_limits<quint64>::max()) { stop(); return; }
    const QString executable = m_probeExecutable.isEmpty()
        ? QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("desktop-monitor-sensor-probe"))
        : m_probeExecutable;
    SensorSnapshot snapshot = query(executable, m_hwmonRoot, m_thermalRoot);
    snapshot.sequence = ++m_sequence;
    snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
    emit snapshotReady(snapshot);
}
