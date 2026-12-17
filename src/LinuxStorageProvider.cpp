#include "LinuxStorageProvider.h"

#include "StorageProbe.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QProcess>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {
RawStoragePair unavailablePair(const QString &error)
{
    RawStoragePair pair;
    pair.system.error = error;
    pair.home.error = error;
    return pair;
}

RawStoragePair probe(const QString &executable, const QString &systemPath, const QString &homePath)
{
    constexpr int timeoutMs = 2000;
    QProcess process;
    // Diagnostic paths or a noisy helper must not reach the interface or fill
    // an unbounded stderr buffer. Only the bounded stdout protocol is consumed.
    process.setStandardErrorFile(QProcess::nullDevice());
    const auto stopProcess = [&] {
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
        }
    };
    QElapsedTimer deadline;
    deadline.start();
    process.start(executable, {systemPath, homePath}, QIODevice::ReadOnly);
    if (!process.waitForStarted(timeoutMs)) {
        stopProcess();
        return unavailablePair(QStringLiteral("Storage probe could not start"));
    }
    QByteArray output;
    QString failure;
    auto readOutput = [&] {
        const qint64 remaining = StorageProbe::outputLimit - output.size();
        if (process.bytesAvailable() > remaining) {
            failure = QStringLiteral("Storage probe output exceeds the supported limit");
            return;
        }
        output += process.read(remaining + 1);
        if (output.size() > StorageProbe::outputLimit) {
            failure = QStringLiteral("Storage probe output exceeds the supported limit");
        }
    };
    while (process.state() != QProcess::NotRunning && failure.isEmpty()) {
        readOutput();
        if (!failure.isEmpty()) break;
        const qint64 remainingTime = timeoutMs - deadline.elapsed();
        if (remainingTime <= 0) {
            failure = QStringLiteral("Storage probe timed out");
            break;
        }
        // Wake on the first stdout chunk, rather than letting a noisy helper
        // accumulate output for the entire wait interval before enforcing the cap.
        process.waitForReadyRead(static_cast<int>(std::min<qint64>(50, remainingTime)));
    }
    if (!failure.isEmpty()) {
        stopProcess();
        return unavailablePair(failure);
    }
    readOutput();
    if (!failure.isEmpty()) return unavailablePair(failure);
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        return unavailablePair(QStringLiteral("Storage probe failed"));
    }
    RawStoragePair pair;
    QString error;
    if (!StorageProbe::decode(output, pair, error)) return unavailablePair(error);
    return pair;
}
}

StorageReading LinuxStorage::normalize(const RawStorageVolume &raw)
{
    StorageReading reading;
    reading.readOnly = raw.readOnly;
    reading.mountPoint = raw.mountPoint;
    reading.device = raw.device;
    reading.fileSystemType = raw.fileSystemType;
    reading.subvolume = raw.subvolume;
    if (!raw.error.isEmpty()) {
        reading.error = raw.error;
        return reading;
    }
    if (!raw.valid || raw.mountPoint.isEmpty()) {
        reading.error = QStringLiteral("Storage volume is not mounted or accessible");
        return reading;
    }
    if (!raw.ready) {
        reading.error = QStringLiteral("Storage volume is not ready");
        return reading;
    }
    if (raw.totalBytes <= 0 || raw.freeBytes < 0 || raw.availableBytes < 0
        || raw.freeBytes > raw.totalBytes || raw.availableBytes > raw.freeBytes) {
        reading.error = QStringLiteral("Storage byte counts are outside the supported range");
        return reading;
    }
    const auto used = raw.totalBytes - raw.freeBytes;
    reading.percentage = static_cast<double>(100.0L * static_cast<long double>(used)
                                             / static_cast<long double>(raw.totalBytes));
    if (!std::isfinite(reading.percentage) || reading.percentage < 0 || reading.percentage > 100) {
        reading.percentage = 0;
        reading.error = QStringLiteral("Storage utilization is outside the supported range");
        return reading;
    }
    reading.available = true;
    reading.totalBytes = raw.totalBytes;
    reading.freeBytes = raw.freeBytes;
    reading.availableBytes = raw.availableBytes;
    return reading;
}

LinuxStorageProvider::LinuxStorageProvider(QString systemPath, QString homePath, int intervalMs,
                                         QObject *parent, Reader reader, QString probeExecutable)
    : QObject(parent), m_systemPath(std::move(systemPath)), m_homePath(std::move(homePath))
    , m_intervalMs(std::max(1, intervalMs)), m_reader(std::move(reader))
    , m_probeExecutable(std::move(probeExecutable))
{
}

void LinuxStorageProvider::start()
{
    if (m_timer && m_timer->isActive()) return;
    if (!m_timer) {
        m_timer = new QTimer(this);
        m_timer->setInterval(m_intervalMs);
        connect(m_timer, &QTimer::timeout, this, &LinuxStorageProvider::sampleNow);
    }
    sampleNow();
    m_timer->start();
}

void LinuxStorageProvider::stop()
{
    if (m_timer) m_timer->stop();
}

void LinuxStorageProvider::sampleNow()
{
    if (m_sequence == std::numeric_limits<quint64>::max()) {
        stop();
        return;
    }
    StorageSnapshot snapshot;
    snapshot.sequence = ++m_sequence;
    RawStoragePair pair;
    if (m_reader) {
        const QString home = m_homePath.isEmpty() ? QDir::homePath() : m_homePath;
        pair.system = m_reader(m_systemPath);
        pair.home = m_reader(home);
    } else {
        const QString executable = m_probeExecutable.isEmpty()
            ? QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("desktop-monitor-storage-probe"))
            : m_probeExecutable;
        pair = probe(executable, m_systemPath, m_homePath);
    }
    snapshot.system = LinuxStorage::normalize(pair.system);
    snapshot.home = LinuxStorage::normalize(pair.home);
    snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
    emit snapshotReady(snapshot);
}
