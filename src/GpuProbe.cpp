#include "GpuProbe.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <cmath>

namespace {
QByteArray readSmall(const QString &path, qint64 limit = 4096)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto bytes = file.read(limit + 1);
    return file.error() == QFileDevice::NoError && bytes.size() <= limit ? bytes : QByteArray();
}
QString vendorName(const QByteArray &vendor)
{
    const auto value = vendor.trimmed().toLower();
    if (value == "0x1002") return QStringLiteral("AMD graphics");
    if (value == "0x8086") return QStringLiteral("Intel graphics");
    if (value == "0x10de") return QStringLiteral("NVIDIA graphics");
    return QStringLiteral("Graphics adapter");
}
QByteArray nvidiaOutput(const QString &program)
{
    if (program.isEmpty()) return {};
    QProcess process;
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(program, {QStringLiteral("--query-gpu=uuid,pci.bus_id,utilization.gpu"),
                            QStringLiteral("--format=csv,noheader,nounits")}, QIODevice::ReadOnly);
    QByteArray output;
    QElapsedTimer elapsed;
    elapsed.start();
    if (!process.waitForStarted(300)) {
        if (process.state() != QProcess::NotRunning) { process.kill(); process.waitForFinished(300); }
        return {};
    }
    while (process.state() != QProcess::NotRunning && elapsed.elapsed() < 800) {
        process.waitForReadyRead(20);
        if (process.bytesAvailable() > GpuProbe::outputLimit - output.size()) break;
        output += process.read(GpuProbe::outputLimit - output.size() + 1);
        if (output.size() > GpuProbe::outputLimit) break;
    }
    if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(300);
        return {};
    }
    if (process.bytesAvailable() > GpuProbe::outputLimit - output.size()) return {};
    output += process.read(GpuProbe::outputLimit - output.size() + 1);
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0
        || output.size() > GpuProbe::outputLimit) return {};
    return output;
}
}

QString GpuProbe::normalizedPci(const QString &text)
{
    static const QRegularExpression pattern(QStringLiteral("^([0-9a-fA-F]{4}|[0-9a-fA-F]{8}):([0-9a-fA-F]{2}):([0-9a-fA-F]{2})\\.([0-7])$"));
    const auto match = pattern.match(text.trimmed());
    if (!match.hasMatch()) return {};
    bool ok = false;
    const auto domain = match.captured(1).toUInt(&ok, 16);
    if (!ok || domain > 65535) return {};
    return QStringLiteral("%1:%2:%3.%4").arg(domain, 4, 16, QLatin1Char('0'))
        .arg(match.captured(2).toLower(), match.captured(3).toLower(), match.captured(4));
}

bool GpuProbe::parsePercentage(const QByteArray &bytes, double &percentage)
{
    const auto text = bytes.trimmed();
    static const QRegularExpression number(QStringLiteral("^(?:[0-9]+)(?:\\.[0-9]+)?$"));
    if (!number.match(QString::fromLatin1(text)).hasMatch()) return false;
    bool ok = false;
    const double value = text.toDouble(&ok);
    if (!ok || !std::isfinite(value) || value < 0 || value > 100) return false;
    percentage = value;
    return true;
}

bool GpuProbe::parseNvidia(const QByteArray &bytes, QVector<NvidiaReading> &rows)
{
    rows.clear();
    if (bytes.isEmpty() || bytes.size() > outputLimit) return false;
    QSet<QString> keys;
    QVector<NvidiaReading> parsed;
    for (const auto &line : bytes.split('\n')) {
        if (line.trimmed().isEmpty()) continue;
        const auto columns = line.split(',');
        if (columns.size() != 3 || parsed.size() >= adapterLimit) return false;
        NvidiaReading row;
        row.uuid = QString::fromLatin1(columns[0].trimmed());
        static const QRegularExpression uuid(QStringLiteral("^GPU-[a-zA-Z0-9-]{8,80}$"));
        if (!uuid.match(row.uuid).hasMatch() || keys.contains(row.uuid)) return false;
        keys.insert(row.uuid);
        row.pci = normalizedPci(QString::fromLatin1(columns[1].trimmed()));
        if (row.pci.isEmpty() && columns[1].trimmed() != "N/A" && columns[1].trimmed() != "[N/A]") return false;
        row.available = parsePercentage(columns[2], row.percentage);
        const auto util = columns[2].trimmed();
        if (!row.available && util != "N/A" && util != "[N/A]" && util != "Not Supported" && util != "[Not Supported]") return false;
        parsed.append(row);
    }
    if (parsed.isEmpty()) return false;
    rows = parsed;
    return true;
}

GpuSnapshot GpuProbe::collect(const QString &drmRoot, const QString &nvidiaExecutable)
{
    GpuSnapshot result;
    const QDir root(drmRoot);
    const QString program = nvidiaExecutable.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("nvidia-smi")) : nvidiaExecutable;
    QVector<NvidiaReading> nvidia;
    parseNvidia(nvidiaOutput(program), nvidia);
    QMap<QString, GpuReading> discovered;
    bool nvidiaDrmPresent = false;
    static const QRegularExpression cardName(QStringLiteral("^card[0-9]+$"));
    const auto entries = root.entryList({QStringLiteral("card*")}, QDir::Dirs | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
    for (const auto &entry : entries) {
        if (!cardName.match(entry).hasMatch()) continue;
        const QString device = QFileInfo(root.filePath(entry + QStringLiteral("/device"))).canonicalFilePath();
        if (device.isEmpty()) continue; // No physical identity: don't use unstable card indices.
        const QString pci = normalizedPci(QFileInfo(device).fileName());
        const QString key = pci.isEmpty() ? QStringLiteral("device:") + device : QStringLiteral("pci:") + pci;
        if (discovered.contains(key)) continue;
        if (discovered.size() >= adapterLimit) { result.error = QStringLiteral("GPU inventory exceeds the supported limit"); return result; }
        GpuReading row;
        row.itemKey = key;
        const auto vendor = readSmall(QDir(device).filePath(QStringLiteral("vendor"))).trimmed().toLower();
        const bool nvidiaDevice = vendor == "0x10de";
        nvidiaDrmPresent = nvidiaDrmPresent || nvidiaDevice;
        row.displayName = vendorName(vendor);
        if (!pci.isEmpty()) row.displayName += QStringLiteral(" · ") + pci;
        const QString driver = QFileInfo(QDir(device).filePath(QStringLiteral("driver"))).canonicalFilePath();
        const QString driverName = QFileInfo(driver).fileName();
        row.detail = QStringLiteral("GPU usage is not exposed by this driver");
        const auto busy = readSmall(QDir(device).filePath(QStringLiteral("gpu_busy_percent")));
        if (!busy.isEmpty()) {
            row.available = parsePercentage(busy, row.percentage);
            row.detail = row.available ? QStringLiteral("Source: Linux gpu_busy_percent") : QStringLiteral("Driver GPU usage is invalid or outside 0–100%");
        }
        bool associatedVendorReading = false;
        for (const auto &native : nvidia) {
            if (!pci.isEmpty() && native.pci == pci && nvidiaDevice) {
                associatedVendorReading = true;
                row.available = native.available;
                row.percentage = native.percentage;
                row.detail = native.available ? QStringLiteral("Source: NVIDIA nvidia-smi utilization.gpu") : QStringLiteral("NVIDIA reports GPU utilization as unsupported");
            }
        }
        if (nvidiaDevice && !associatedVendorReading && !row.available) {
            for (const auto &native : nvidia) {
                if (native.pci.isEmpty()) {
                    row.detail = QStringLiteral("NVIDIA usage could not be associated with this adapter: PCI identity is unavailable");
                    break;
                }
            }
        }
        if (!driverName.isEmpty()) row.detail += QStringLiteral(" · Driver: ") + driverName;
        discovered.insert(key, row);
    }
    for (const auto &native : nvidia) {
        // A UUID-only result may alias any detected NVIDIA DRM node. Do not
        // invent another physical adapter or guess which utilization belongs
        // to which node. In a headless inventory the UUID is its own identity.
        if (native.pci.isEmpty() && nvidiaDrmPresent) continue;
        const QString key = native.pci.isEmpty() ? QStringLiteral("nvidia:") + native.uuid : QStringLiteral("pci:") + native.pci;
        if (discovered.contains(key)) continue;
        if (discovered.size() >= adapterLimit) { result.error = QStringLiteral("GPU inventory exceeds the supported limit"); return result; }
        GpuReading row{key, QStringLiteral("NVIDIA graphics"), native.available, native.percentage,
                       native.available ? QStringLiteral("Source: NVIDIA nvidia-smi utilization.gpu") : QStringLiteral("NVIDIA reports GPU utilization as unsupported")};
        if (!native.pci.isEmpty()) row.displayName += QStringLiteral(" · ") + native.pci;
        discovered.insert(key, row);
    }
    result.readings = discovered.values();
    if (!root.exists() && result.readings.isEmpty()) result.error = QStringLiteral("Linux DRM inventory is unavailable");
    return result;
}

QByteArray GpuProbe::encode(const GpuSnapshot &snapshot)
{
    QJsonArray rows;
    for (const auto &row : snapshot.readings) rows.append(QJsonObject{{"key", row.itemKey}, {"name", row.displayName},
        {"available", row.available}, {"percentage", row.available ? QJsonValue(row.percentage) : QJsonValue()}, {"detail", row.detail}});
    return QJsonDocument(QJsonObject{{"version", 1}, {"error", snapshot.error}, {"rows", rows}}).toJson(QJsonDocument::Compact);
}

bool GpuProbe::decode(const QByteArray &payload, GpuSnapshot &snapshot, QString &error)
{
    if (payload.isEmpty() || payload.size() > outputLimit) { error = QStringLiteral("GPU probe output is empty or oversized"); return false; }
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(payload, &parse);
    const auto object = doc.object();
    if (parse.error != QJsonParseError::NoError || !doc.isObject() || object.size() != 3
        || !object["version"].isDouble() || object["version"].toDouble() != 1
        || !object["error"].isString() || !object["rows"].isArray() || object["rows"].toArray().size() > adapterLimit) {
        error = QStringLiteral("GPU probe returned an invalid protocol"); return false;
    }
    GpuSnapshot decoded;
    decoded.error = object["error"].toString();
    if (decoded.error.size() > 1024) { error = QStringLiteral("GPU diagnostic exceeds the supported limit"); return false; }
    QSet<QString> keys;
    for (const auto &value : object["rows"].toArray()) {
        const auto row = value.toObject();
        if (!value.isObject() || row.size() != 5 || !row["key"].isString() || !row["name"].isString()
            || !row["available"].isBool() || !row["detail"].isString()) { error = QStringLiteral("GPU probe row is incomplete"); return false; }
        GpuReading reading{row["key"].toString(), row["name"].toString(), row["available"].toBool(), 0, row["detail"].toString()};
        if (reading.itemKey.isEmpty() || reading.itemKey.size() > 1024 || keys.contains(reading.itemKey)
            || reading.displayName.isEmpty() || reading.displayName.size() > 1024 || reading.detail.size() > 1024
            || (reading.available && (!row["percentage"].isDouble() || !std::isfinite(row["percentage"].toDouble()) || row["percentage"].toDouble() < 0 || row["percentage"].toDouble() > 100))
            || (!reading.available && !row["percentage"].isNull())) { error = QStringLiteral("GPU probe row is invalid"); return false; }
        reading.percentage = reading.available ? row["percentage"].toDouble() : 0;
        keys.insert(reading.itemKey);
        decoded.readings.append(reading);
    }
    snapshot = decoded;
    error.clear();
    return true;
}
