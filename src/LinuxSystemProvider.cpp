#include "LinuxSystemProvider.h"

#include <QDir>
#include <QFile>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace {
constexpr qint64 cpuLineLimit = 4096;
constexpr qint64 memoryFileLimit = 64 * 1024;

bool unsignedDecimal(const QByteArray &text, quint64 &value)
{
    if (text.isEmpty()) {
        return false;
    }
    for (char character : text) {
        if (character < '0' || character > '9') {
            return false;
        }
    }
    bool ok = false;
    value = text.toULongLong(&ok, 10);
    return ok;
}

bool addWithoutOverflow(quint64 &sum, quint64 value)
{
    if (value > std::numeric_limits<quint64>::max() - sum) {
        return false;
    }
    sum += value;
    return true;
}

struct ReadResult
{
    QByteArray contents;
    QString error;
};

ReadResult readProcFile(const QString &path, const QString &label, qint64 limit,
                        bool firstLineOnly)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {{}, QStringLiteral("Cannot read %1").arg(label)};
    }
    // /proc files commonly report a size of zero. Read a bounded amount without
    // trusting QFile::size() or atEnd() before the first read.
    // readLine reserves one byte for its terminator, unlike read. Request two
    // extra bytes so an overlong CPU line cannot be silently truncated at limit.
    const QByteArray contents = firstLineOnly ? file.readLine(limit + 2)
                                              : file.read(limit + 1);
    if (file.error() != QFileDevice::NoError) {
        return {{}, QStringLiteral("Cannot read %1").arg(label)};
    }
    if (contents.size() > limit) {
        return {{}, QStringLiteral("%1 exceeds the supported read limit").arg(label)};
    }
    return {contents, {}};
}
} // namespace

LinuxProc::CpuCounters LinuxProc::parseCpuStat(const QByteArray &contents)
{
    CpuCounters result;
    QByteArray line;
    for (const QByteArray &candidate : contents.split('\n')) {
        line = candidate.simplified();
        if (!line.isEmpty()) {
            break;
        }
    }
    const auto fields = line.split(' ');
    if (fields.size() < 5 || fields.size() > 11 || fields.first() != "cpu") {
        result.error = QStringLiteral("CPU aggregate counters are missing or malformed");
        return result;
    }
    result.count = std::min<int>(8, fields.size() - 1);
    for (qsizetype field = 1; field < fields.size(); ++field) {
        quint64 value = 0;
        if (!unsignedDecimal(fields.at(field), value)) {
            result.error = QStringLiteral("CPU counters are not valid unsigned integers");
            return result;
        }
        if (field <= result.count) {
            result.counters.at(static_cast<std::size_t>(field - 1)) = value;
            if (!addWithoutOverflow(result.total, value)) {
                result.error = QStringLiteral("CPU counter total exceeds the supported range");
                return result;
            }
        }
    }
    // USER_HZ cancels out in the ratio. Treat idle + iowait as non-busy time.
    // Guest time is already included in user/nice, so only sum the first eight
    // columns. See docs.kernel.org/filesystems/proc.html (/proc/stat).
    result.idle = result.counters.at(3);
    if (!addWithoutOverflow(result.idle, result.counters.at(4))) {
        result.error = QStringLiteral("CPU idle counter exceeds the supported range");
        return result;
    }
    result.valid = true;
    return result;
}

HardwareReading LinuxProc::cpuUsage(const CpuCounters &previous, const CpuCounters &current)
{
    HardwareReading result;
    if (!current.valid) {
        result.error = current.error.isEmpty() ? QStringLiteral("CPU counters are unavailable")
                                               : current.error;
        return result;
    }
    if (!previous.valid) {
        result.error = QStringLiteral("Collecting CPU baseline");
        return result;
    }
    if (previous.count != current.count || current.total < previous.total
        || current.idle < previous.idle) {
        result.error = QStringLiteral("CPU counters changed; collecting a new baseline");
        return result;
    }
    for (int field = 0; field < current.count; ++field) {
        // The kernel documents that iowait can decrease. Do not clamp a
        // negative interval into a plausible-looking utilization reading.
        if (current.counters.at(static_cast<std::size_t>(field))
            < previous.counters.at(static_cast<std::size_t>(field))) {
            result.error = QStringLiteral("CPU counters changed; collecting a new baseline");
            return result;
        }
    }
    const quint64 totalDelta = current.total - previous.total;
    const quint64 idleDelta = current.idle - previous.idle;
    if (totalDelta == 0 || idleDelta > totalDelta) {
        result.error = QStringLiteral("CPU interval has no usable counter progress");
        return result;
    }
    const long double percentage = 100.0L * static_cast<long double>(totalDelta - idleDelta)
                                  / static_cast<long double>(totalDelta);
    result.percentage = static_cast<double>(percentage);
    if (!std::isfinite(result.percentage) || result.percentage < 0 || result.percentage > 100) {
        result.percentage = 0;
        result.error = QStringLiteral("CPU utilization is outside the supported range");
        return result;
    }
    result.available = true;
    return result;
}

LinuxProc::MemoryReading LinuxProc::parseMemoryInfo(const QByteArray &contents)
{
    MemoryReading result;
    bool haveTotal = false;
    bool haveAvailable = false;
    for (const QByteArray &line : contents.split('\n')) {
        const auto fields = line.simplified().split(' ');
        if (fields.first() != "MemTotal:" && fields.first() != "MemAvailable:") {
            continue;
        }
        const bool isTotal = fields.first() == "MemTotal:";
        if ((isTotal && haveTotal) || (!isTotal && haveAvailable)) {
            result.reading.error = QStringLiteral("Memory fields are duplicated");
            return result;
        }
        quint64 kibibytes = 0;
        if (fields.size() != 3 || fields.at(2) != "kB"
            || !unsignedDecimal(fields.at(1), kibibytes)
            || kibibytes > std::numeric_limits<quint64>::max() / 1024) {
            result.reading.error = QStringLiteral("Memory fields have an invalid value or unit");
            return result;
        }
        if (isTotal) {
            result.totalBytes = kibibytes * 1024;
            haveTotal = true;
        } else {
            result.availableBytes = kibibytes * 1024;
            haveAvailable = true;
        }
    }
    if (!haveTotal || !haveAvailable) {
        result.reading.error = QStringLiteral("MemTotal or MemAvailable is not reported");
        return result;
    }
    if (result.totalBytes == 0 || result.availableBytes > result.totalBytes) {
        result.reading.error = QStringLiteral("Memory totals are outside the supported range");
        return result;
    }
    // MemAvailable includes memory the kernel estimates it can reclaim for new
    // applications. MemFree alone would misleadingly count useful cache as used.
    result.reading.percentage = static_cast<double>(100.0L
        * static_cast<long double>(result.totalBytes - result.availableBytes)
        / static_cast<long double>(result.totalBytes));
    result.reading.available = true;
    return result;
}

LinuxSystemProvider::LinuxSystemProvider(QString procRoot, int intervalMs, QObject *parent)
    : QObject(parent)
    , m_procRoot(std::move(procRoot))
    , m_intervalMs(std::max(1, intervalMs))
{
}

void LinuxSystemProvider::start()
{
    if (m_timer && m_timer->isActive()) {
        return;
    }
    if (!m_timer) {
        m_timer = new QTimer(this);
        m_timer->setInterval(m_intervalMs);
        connect(m_timer, &QTimer::timeout, this, &LinuxSystemProvider::sampleNow);
    }
    m_previous = {};
    sampleNow();
    m_timer->start();
}

void LinuxSystemProvider::stop()
{
    if (m_timer) {
        m_timer->stop();
    }
    m_previous = {};
}

void LinuxSystemProvider::sampleNow()
{
    // Prevent even a theoretical sequence wrap from looking like a new stream.
    if (m_sequence == std::numeric_limits<quint64>::max()) {
        stop();
        return;
    }
    SystemSnapshot snapshot;
    snapshot.sequence = ++m_sequence;
    const QDir proc(m_procRoot);
    const auto cpuFile = readProcFile(proc.filePath(QStringLiteral("stat")),
                                     QStringLiteral("CPU counters"), cpuLineLimit, true);
    if (cpuFile.error.isEmpty()) {
        const auto current = LinuxProc::parseCpuStat(cpuFile.contents);
        snapshot.cpu = LinuxProc::cpuUsage(m_previous, current);
        // Rebase even on zero progress or a counter decrease. A malformed read
        // resets the baseline, so recovery needs two valid CPU samples.
        m_previous = current;
    } else {
        snapshot.cpu.error = cpuFile.error;
        m_previous = {};
    }
    const auto memoryFile = readProcFile(proc.filePath(QStringLiteral("meminfo")),
                                        QStringLiteral("memory counters"), memoryFileLimit, false);
    if (memoryFile.error.isEmpty()) {
        const auto memory = LinuxProc::parseMemoryInfo(memoryFile.contents);
        snapshot.memory = memory.reading;
        if (memory.reading.available) {
            snapshot.memoryTotalBytes = memory.totalBytes;
            snapshot.memoryAvailableBytes = memory.availableBytes;
        }
    } else {
        snapshot.memory.error = memoryFile.error;
    }
    snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc();
    emit snapshotReady(snapshot);
}
