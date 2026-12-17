#include "InstallationCheck.h"

#include "GpuProbe.h"
#include "SensorProbe.h"
#include "StorageProbe.h"
#include "WorkspaceProbe.h"

#include <QCoreApplication>
#include <QDir>
#include <QTextStream>

#include <utility>

namespace {
struct Probe { QString name; QStringList arguments; qsizetype limit; };
const QList<Probe> probes{
    {QStringLiteral("desktop-monitor-storage-probe"), {QStringLiteral("/"), QString()}, StorageProbe::outputLimit},
    {QStringLiteral("desktop-monitor-sensor-probe"), {QStringLiteral("/sys/class/hwmon"), QStringLiteral("/sys/class/thermal")}, SensorProbe::outputLimit},
    {QStringLiteral("desktop-monitor-gpu-probe"), {QStringLiteral("/sys/class/drm")}, GpuProbe::outputLimit},
    {QStringLiteral("desktop-monitor-workspace-probe"), {}, WorkspaceProbe::outputLimit}
};
}

InstallationCheck::InstallationCheck(std::function<void(int)> completed, QObject *parent)
    : QObject(parent), m_completed(std::move(completed))
{
    m_process.setStandardErrorFile(QProcess::nullDevice());
    m_deadline.setSingleShot(true);
    m_deadline.setInterval(3000);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &InstallationCheck::readOutput);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (!m_done && error == QProcess::FailedToStart)
            finish(1, QStringLiteral("Installation self-test failed: companion could not start: ") + probes[m_index].name);
    });
    connect(&m_deadline, &QTimer::timeout, this, [this] {
        if (m_done) return;
        m_failure = QStringLiteral("companion query timed out");
        m_process.kill();
    });
    connect(&m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int code, QProcess::ExitStatus status) {
        if (m_done) return;
        m_deadline.stop();
        readOutput();
        if (m_done) return;
        QString error;
        if (m_failure.isEmpty() && (status != QProcess::NormalExit || code != 0))
            m_failure = QStringLiteral("companion exited unsuccessfully");
        if (m_failure.isEmpty() && !decodeCurrent(error)) m_failure = error;
        if (!m_failure.isEmpty()) {
            finish(1, QStringLiteral("Installation self-test failed: %1: %2").arg(probes[m_index].name, m_failure));
            return;
        }
        ++m_index;
        QTimer::singleShot(0, this, &InstallationCheck::next);
    });
}

InstallationCheck::~InstallationCheck()
{
    if (m_process.state() != QProcess::NotRunning) {
        m_process.kill();
        m_process.waitForFinished(1000);
    }
}

void InstallationCheck::start() { QTimer::singleShot(0, this, &InstallationCheck::next); }

void InstallationCheck::next()
{
    if (m_done) return;
    if (m_index == probes.size()) {
        finish(0, {});
        return;
    }
    m_output.clear();
    m_failure.clear();
    const auto &probe = probes[m_index];
    m_deadline.start();
    m_process.start(QDir(QCoreApplication::applicationDirPath()).filePath(probe.name), probe.arguments, QIODevice::ReadOnly);
}

void InstallationCheck::readOutput()
{
    if (m_done || m_index >= probes.size()) return;
    const auto remaining = probes[m_index].limit - m_output.size();
    if (m_process.bytesAvailable() > remaining) {
        m_failure = QStringLiteral("companion output exceeded its supported limit");
        if (m_process.state() != QProcess::NotRunning) m_process.kill();
        return;
    }
    m_output += m_process.read(remaining + 1);
    if (m_output.size() > probes[m_index].limit) {
        m_failure = QStringLiteral("companion output exceeded its supported limit");
        if (m_process.state() != QProcess::NotRunning) m_process.kill();
    }
}

bool InstallationCheck::decodeCurrent(QString &error) const
{
    switch (m_index) {
    case 0: { RawStoragePair result; return StorageProbe::decode(m_output, result, error); }
    case 1: { SensorSnapshot result; return SensorProbe::decode(m_output, result, error); }
    case 2: { GpuSnapshot result; return GpuProbe::decode(m_output, result, error); }
    case 3: { WorkspaceSnapshot result; return WorkspaceProbe::decode(m_output, result, error); }
    default: error = QStringLiteral("unknown companion"); return false;
    }
}

void InstallationCheck::finish(int code, const QString &message)
{
    if (m_done) return;
    m_done = true;
    m_deadline.stop();
    if (!message.isEmpty())
        QTextStream(code ? stderr : stdout) << message << Qt::endl;
    m_completed(code);
}
