#include "LinuxDiskActivityProvider.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>

#include <algorithm>
#include <limits>
#include <utility>
#include <time.h>

namespace {
constexpr int maximumInventoryEntries = 4096;
constexpr int maximumStatLines = 16384;
constexpr int maximumLine = 4096;

qint64 bootTimeMs()
{
    timespec value{};
    if (::clock_gettime(CLOCK_BOOTTIME, &value) != 0 || value.tv_sec < 0
        || value.tv_nsec < 0 || value.tv_nsec >= 1000000000L
        || static_cast<quint64>(value.tv_sec) > static_cast<quint64>((std::numeric_limits<qint64>::max() - 999) / 1000)) return -1;
    // Unlike CLOCK_MONOTONIC, BOOTTIME includes suspend, so a resume gap
    // invalidates the old interval instead of presenting suspended time as idle.
    return static_cast<qint64>(value.tv_sec) * 1000 + value.tv_nsec / 1000000;
}

bool unsignedDecimal(const QByteArray &text, quint64 &number)
{
    if (text.isEmpty()) return false;
    for (const char ch : text) if (ch < '0' || ch > '9') return false;
    bool ok = false;
    number = text.toULongLong(&ok, 10);
    return ok;
}

bool deviceNumber(const QByteArray &text, quint32 &major, quint32 &minor)
{
    const auto parts = text.trimmed().split(':');
    quint64 first = 0, second = 0;
    if (parts.size() != 2 || !unsignedDecimal(parts[0], first) || !unsignedDecimal(parts[1], second)
        || first > std::numeric_limits<quint32>::max() || second > std::numeric_limits<quint32>::max()) return false;
    major = static_cast<quint32>(first); minor = static_cast<quint32>(second);
    return true;
}

QString numberKey(quint32 major, quint32 minor)
{
    return QString::number(major) + QLatin1Char(':') + QString::number(minor);
}

bool validDeviceName(const QByteArray &name)
{
    if (name.isEmpty() || name.size() > 128) return false;
    for (const char ch : name) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9')
              || ch == '_' || ch == '-' || ch == '.' || ch == '!')) return false;
    }
    return name != "." && name != "..";
}

struct ReadResult { QByteArray contents; QString error; };
ReadResult readBounded(const QString &path, qint64 limit, const QString &label)
{
    // These inputs are kernel text files, not device nodes or streams. Checking
    // the type before opening also keeps fixture FIFOs from blocking the worker.
    const QFileInfo info(path);
    if (!info.isFile()) return {{}, QStringLiteral("%1 is missing or is not a regular kernel text file").arg(label)};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {{}, QStringLiteral("Cannot read %1").arg(label)};
    const auto data = file.read(limit + 1);
    if (file.error() != QFileDevice::NoError) return {{}, QStringLiteral("Cannot read %1").arg(label)};
    if (data.size() > limit) return {{}, QStringLiteral("%1 exceeds the supported read limit").arg(label)};
    return {data, {}};
}

bool pseudoDevice(const QString &name)
{
    static const QRegularExpression pseudo(QStringLiteral("^(?:(?:loop|ram|zram|dm-|md|nbd|rbd|zd)[0-9]|mmcblk[0-9]+(?:boot[0-9]+|rpmb)$)"));
    return pseudo.match(name).hasMatch();
}
}

LinuxDiskActivityProvider::LinuxDiskActivityProvider(QString sysBlockRoot, QString diskstatsPath,
                                                   int intervalMs, QObject *parent, Clock clock)
    : QObject(parent), m_sysBlockRoot(std::move(sysBlockRoot)), m_diskstatsPath(std::move(diskstatsPath)),
      m_intervalMs(qMax(20, intervalMs)), m_clock(std::move(clock))
{
    qRegisterMetaType<DiskActivitySnapshot>();
}

DiskActivityInventory LinuxDiskActivityProvider::discover(const QString &sysBlockRoot)
{
    DiskActivityInventory inventory;
    const QFileInfo root(sysBlockRoot);
    if (!root.isDir() || !root.isReadable()) {
        inventory.error = QStringLiteral("Linux block-device inventory is unavailable");
        return inventory;
    }
    QSet<QString> identities;
    QSet<QString> numbers;
    QDirIterator entries(sysBlockRoot, QDir::Dirs | QDir::NoDotAndDotDot | QDir::System);
    int scanned = 0;
    while (entries.hasNext()) {
        entries.next();
        if (++scanned > maximumInventoryEntries) { inventory.truncated = true; break; }
        const QString name = entries.fileName();
        const QString path = entries.filePath();
        if (!validDeviceName(name.toLatin1()) || pseudoDevice(name)
            || QFileInfo::exists(QDir(path).filePath(QStringLiteral("partition")))) continue;
        const QString canonical = QFileInfo(path).canonicalFilePath();
        if (canonical.isEmpty()) { inventory.error = QStringLiteral("A block-device identity changed during discovery"); continue; }
        // Whole hardware-backed disks include SATA/SCSI, USB, NVMe and virtio
        // disks exposed by a VM. Stacked/pseudo block devices would otherwise
        // count the same I/O again. Never read serials, WWNs or device contents.
        if (canonical.contains(QStringLiteral("/virtual/block/"))
            || !QFileInfo(QDir(path).filePath(QStringLiteral("device"))).isDir()) continue;
        const QString hiddenPath = QDir(path).filePath(QStringLiteral("hidden"));
        if (QFileInfo::exists(hiddenPath)) {
            const auto hidden = readBounded(hiddenPath, 16, QStringLiteral("Block-device visibility"));
            const auto flag = hidden.contents.trimmed();
            if (!hidden.error.isEmpty() || (flag != "0" && flag != "1")) {
                inventory.error = QStringLiteral("A whole-disk visibility flag is unavailable or malformed"); continue;
            }
            if (flag == "1") continue; // e.g. hidden per-controller NVMe multipath disks.
        }
        const auto dev = readBounded(QDir(path).filePath(QStringLiteral("dev")), 64, QStringLiteral("Block-device number"));
        DiskActivityDevice device;
        if (!dev.error.isEmpty() || !deviceNumber(dev.contents, device.major, device.minor)) {
            inventory.error = QStringLiteral("A whole-disk device number is unavailable or malformed"); continue;
        }
        device.deviceName = QFileInfo(canonical).fileName(); device.displayName = device.deviceName; device.sysfsPath = canonical;
        const QString number = numberKey(device.major, device.minor);
        device.itemKey = QStringLiteral("block:") + number + QLatin1Char(':') + canonical;
        const QString diskseqPath = QDir(path).filePath(QStringLiteral("diskseq"));
        if (QFileInfo::exists(diskseqPath)) {
            const auto sequence = readBounded(diskseqPath, 64, QStringLiteral("Block-device sequence"));
            quint64 value = 0;
            if (!sequence.error.isEmpty() || !unsignedDecimal(sequence.contents.trimmed(), value)) {
                inventory.error = QStringLiteral("A whole-disk sequence is unavailable or malformed"); continue;
            }
            device.itemKey += QStringLiteral("#") + QString::number(value);
        }
        if (identities.contains(device.itemKey)) continue; // Repeated sysfs alias.
        if (numbers.contains(number)) {
            inventory.error = QStringLiteral("Block-device inventory has conflicting device numbers"); continue;
        }
        identities.insert(device.itemKey); numbers.insert(number); inventory.devices.append(device);
    }
    std::sort(inventory.devices.begin(), inventory.devices.end(), [](const auto &a, const auto &b) { return a.itemKey < b.itemKey; });
    if (inventory.devices.size() > maximumReadings) { inventory.devices.resize(maximumReadings); inventory.truncated = true; }
    return inventory;
}

DiskActivityCounters LinuxDiskActivityProvider::parseDiskstats(const QByteArray &contents)
{
    DiskActivityCounters parsed;
    if (contents.size() > maximumRead) { parsed.error = QStringLiteral("Linux diskstats exceeds the supported read limit"); return parsed; }
    const auto lines = contents.split('\n');
    if (lines.size() > maximumStatLines) { parsed.error = QStringLiteral("Linux diskstats exceeds the supported row count"); return parsed; }
    for (const auto &line : lines) {
        if (line.size() > maximumLine) { parsed.error = QStringLiteral("A Linux diskstats row exceeds the supported read limit"); break; }
        const auto normalized = line.simplified();
        if (normalized.isEmpty()) continue;
        const auto fields = normalized.split(' ');
        quint64 major = 0, minor = 0;
        if (fields.size() < 14 || fields.size() > 64 || !unsignedDecimal(fields[0], major)
            || !unsignedDecimal(fields[1], minor) || major > std::numeric_limits<quint32>::max()
            || minor > std::numeric_limits<quint32>::max() || !validDeviceName(fields[2])) {
            parsed.error = QStringLiteral("Linux diskstats has malformed device metadata or fields"); break;
        }
        quint64 busy = 0;
        for (int i = 3; i < fields.size(); ++i) {
            quint64 number = 0;
            if (!unsignedDecimal(fields[i], number)) { parsed.error = QStringLiteral("Linux diskstats has an invalid or overflowing counter"); break; }
            if (i == 12) busy = number; // stat field 10; field 11 is weighted time.
        }
        if (!parsed.error.isEmpty()) break;
        const QString key = numberKey(static_cast<quint32>(major), static_cast<quint32>(minor));
        if (parsed.devices.contains(key)) { parsed.error = QStringLiteral("Linux diskstats repeats a device number"); break; }
        parsed.devices.insert(key, {QString::fromLatin1(fields[2]), static_cast<quint32>(major), static_cast<quint32>(minor), busy});
    }
    if (!parsed.error.isEmpty()) parsed.devices.clear(); // No partially trusted baseline.
    return parsed;
}

DiskActivityReading LinuxDiskActivityProvider::calculate(const DiskActivityDevice &device,
                                                       const DiskActivityCounter *previous,
                                                       const DiskActivityCounter *current,
                                                       qint64 sampleWindowMs)
{
    DiskActivityReading reading;
    reading.itemKey = device.itemKey; reading.displayName = device.displayName;
    const QString prefix = device.deviceName + QStringLiteral(" · ");
    if (!current || current->major != device.major || current->minor != device.minor || current->deviceName != device.deviceName) {
        reading.detail = prefix + QStringLiteral("Whole-disk I/O counters unavailable; waiting for a fresh baseline"); return reading;
    }
    if (!previous) { reading.detail = prefix + QStringLiteral("Waiting for the second whole-disk I/O sample"); return reading; }
    if (sampleWindowMs <= 0 || sampleWindowMs > maximumSampleGapMs) {
        reading.detail = prefix + QStringLiteral("Sampling interval is invalid or overdue; taking a new I/O baseline"); return reading;
    }
    if (previous->major != current->major || previous->minor != current->minor
        || previous->deviceName != current->deviceName || current->busyMs < previous->busyMs) {
        reading.detail = prefix + QStringLiteral("Whole-disk I/O counters reset or device changed; taking a new baseline"); return reading;
    }
    const quint64 delta = current->busyMs - previous->busyMs;
    const long double busy = static_cast<long double>(delta) * 100.0L / sampleWindowMs;
    reading.available = true;
    reading.percentage = static_cast<double>(std::min(100.0L, busy));
    reading.detail = prefix + QStringLiteral("Kernel I/O busy time (io_ticks field 10): %1 ms over %2 ms. Not storage capacity, throughput, or an NVMe saturation/health diagnosis.")
        .arg(delta).arg(sampleWindowMs);
    if (busy > 100.0L) reading.detail += QStringLiteral(" Display capped at 100% for coarse kernel counter timing.");
    return reading;
}

void LinuxDiskActivityProvider::start()
{
    if (m_running) return;
    m_running = true; m_previous.clear(); m_previousTime = -1;
    if (!m_timer) {
        m_timer = new QTimer(this);
        connect(m_timer, &QTimer::timeout, this, &LinuxDiskActivityProvider::sampleNow);
    }
    sampleNow(); if (m_running) m_timer->start(m_intervalMs);
}

void LinuxDiskActivityProvider::stop()
{
    m_running = false;
    if (m_timer) m_timer->stop();
    m_previous.clear(); m_previousTime = -1;
}

void LinuxDiskActivityProvider::sampleNow()
{
    if (!m_running || m_sequence == std::numeric_limits<quint64>::max()) return;
    const qint64 now = m_clock ? m_clock() : bootTimeMs();
    const qint64 elapsed = now >= 0 && m_previousTime >= 0 && now >= m_previousTime ? now - m_previousTime : 0;
    DiskActivitySnapshot snapshot;
    snapshot.sequence = ++m_sequence; snapshot.collectedAtUtc = QDateTime::currentDateTimeUtc(); snapshot.sampleWindowMs = elapsed;
    const auto inventory = discover(m_sysBlockRoot);
    snapshot.truncated = inventory.truncated; snapshot.error = inventory.error;
    DiskActivityCounters counters;
    if (snapshot.error.isEmpty() && !inventory.devices.isEmpty()) {
        const auto contents = readBounded(m_diskstatsPath, maximumRead, QStringLiteral("Linux diskstats"));
        if (!contents.error.isEmpty()) snapshot.error = contents.error;
        else { counters = parseDiskstats(contents.contents); snapshot.error = counters.error; }
    }
    if (now < 0) snapshot.error = QStringLiteral("Monotonic I/O sampling clock is unavailable");
    QHash<QString, DiskActivityCounter> next;
    int valid = 0;
    for (const auto &device : inventory.devices) {
        const auto current = counters.devices.constFind(numberKey(device.major, device.minor));
        const auto previous = m_previous.constFind(device.itemKey);
        const DiskActivityCounter *currentCounter = current == counters.devices.cend() ? nullptr : &current.value();
        const DiskActivityCounter *previousCounter = previous == m_previous.cend() ? nullptr : &previous.value();
        auto reading = calculate(device, previousCounter, currentCounter, elapsed);
        if (!snapshot.error.isEmpty()) { reading.available = false; reading.percentage = 0; reading.detail = snapshot.error; }
        if (reading.available) ++valid;
        snapshot.readings.append(reading);
        if (snapshot.error.isEmpty() && currentCounter && currentCounter->deviceName == device.deviceName) next.insert(device.itemKey, *currentCounter);
    }
    // Only currently present, parsed devices survive into the next baseline.
    // Missing stats, removal, identity/diskseq changes and global failures break
    // continuity rather than treating an unknown interval as measured idle.
    m_previous = std::move(next); m_previousTime = now >= 0 ? now : -1;
    if (!snapshot.error.isEmpty()) snapshot.summary = snapshot.error;
    else if (inventory.devices.isEmpty()) snapshot.summary = QStringLiteral("Linux exposes no eligible whole-disk I/O devices");
    else if (valid == inventory.devices.size()) snapshot.summary = QStringLiteral("Live kernel I/O busy time for %1 whole disks").arg(valid);
    else snapshot.summary = QStringLiteral("%1 of %2 whole-disk I/O readings available; waiting for valid sample pairs").arg(valid).arg(inventory.devices.size());
    if (snapshot.truncated) snapshot.summary += QStringLiteral(" · Block-device inventory limited to %1 entries").arg(maximumReadings);
    emit snapshotReady(snapshot);
}
