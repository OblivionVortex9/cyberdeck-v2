#include "SensorProbe.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMap>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <utility>

namespace {
constexpr qint64 textLimit = 4096;
constexpr int entryLimit = 4096;

struct TextResult { bool exists = false; bool valid = false; QString text; };

TextResult readText(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        // ENOENT alone is an absent optional flag. A directory entry which
        // exists but cannot be read must not silently authorize a measurement.
        const QFileInfo entry(path);
        return {entry.exists() || entry.isSymLink(), false, {}};
    }
    const QByteArray bytes = file.read(textLimit + 1);
    if (file.error() != QFileDevice::NoError || bytes.size() > textLimit) return {true, false, {}};
    return {true, true, QString::fromUtf8(bytes).trimmed()};
}

QString cleanLabel(const QString &input)
{
    QString text;
    for (QChar ch : input) {
        if (ch.isPrint() || ch.isSpace()) text += ch;
    }
    return text.simplified().left(160);
}

QStringList entries(const QString &path, bool &truncated)
{
    QStringList names;
    QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    while (it.hasNext()) {
        it.next();
        if (names.size() >= entryLimit) { truncated = true; break; }
        names.append(it.fileName());
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool integer(const QString &text, qint64 &value)
{
    static const QRegularExpression pattern(QStringLiteral("^[+-]?[0-9]{1,19}$"));
    if (!pattern.match(text).hasMatch()) return false;
    bool ok = false;
    value = text.toLongLong(&ok);
    return ok;
}

bool temperature(const TextResult &text, qint64 &value)
{
    return text.valid && integer(text.text, value) && value >= -273150 && value <= 1000000;
}

void readValue(const QString &directory, const QString &channel, RawSensorReading &reading)
{
    if (reading.kind == QStringLiteral("temperature")) {
        const auto type = readText(QDir(directory).filePath(channel + QStringLiteral("_type")));
        const QString driver = reading.driver.toLower();
        // Some legacy ADC channels export voltage and require board-specific
        // userspace conversion. Never display those numbers as degrees.
        const bool rawAdc = (driver == QStringLiteral("vt1211") && channel != QStringLiteral("temp2"))
            || driver == QStringLiteral("vt8231");
        const bool unsupportedThermistor = type.exists && type.text == QStringLiteral("4")
            && driver != QStringLiteral("it87") && !(driver == QStringLiteral("vt1211") && channel == QStringLiteral("temp2"));
        if (rawAdc || unsupportedThermistor) {
            reading.error = QStringLiteral("Unsupported sensor conversion; this channel needs board-specific temperature scaling");
            return;
        }
        if (type.exists && (!type.valid || (type.text != QStringLiteral("1") && type.text != QStringLiteral("2")
            && type.text != QStringLiteral("3") && type.text != QStringLiteral("4")
            && type.text != QStringLiteral("5") && type.text != QStringLiteral("6")))) {
            reading.error = QStringLiteral("Temperature sensor type is disabled, unreadable or unsupported");
            return;
        }
    }
    const TextResult fault = readText(QDir(directory).filePath(channel + QStringLiteral("_fault")));
    const TextResult enabled = readText(QDir(directory).filePath(channel + QStringLiteral("_enable")));
    if (fault.exists && (!fault.valid || fault.text != QStringLiteral("0"))) {
        reading.error = QStringLiteral("Sensor reports a fault or an unreadable fault flag");
        return;
    }
    if (enabled.exists && (!enabled.valid || enabled.text != QStringLiteral("1"))) {
        reading.error = QStringLiteral("Sensor is disabled or its enable flag is unreadable");
        return;
    }
    const auto input = readText(QDir(directory).filePath(channel + QStringLiteral("_input")));
    qint64 value = 0;
    const bool valid = reading.kind == QStringLiteral("temperature")
        ? temperature(input, value)
        : input.valid && integer(input.text, value) && value >= 0 && value <= 1000000;
    if (!valid) {
        reading.error = QStringLiteral("Sensor reading is missing, inaccessible or invalid");
        return;
    }
    reading.available = true;
    reading.rawValue = value;
}

void readLimits(const QString &directory, const QString &channel, RawSensorReading &reading)
{
    reading.hasHigh = temperature(readText(QDir(directory).filePath(channel + QStringLiteral("_max"))), reading.highMilliC);
    reading.hasCritical = temperature(readText(QDir(directory).filePath(channel + QStringLiteral("_crit"))), reading.criticalMilliC);
}

QString physicalIdentity(const QString &chip, const QString &driver)
{
    const QString resolved = QFileInfo(chip).canonicalFilePath();
    if (resolved.isEmpty()) return {};
    const QFileInfo target(resolved);
    static const QRegularExpression registration(QStringLiteral("^hwmon[0-9]+$"));
    const QString physical = QFileInfo(QDir(chip).filePath(QStringLiteral("device"))).canonicalFilePath();
    if (!physical.isEmpty()) return QStringLiteral("hwmon:") + physical + QLatin1Char(':') + driver;
    if (registration.match(target.fileName()).hasMatch() && QFileInfo(chip).isSymLink()) {
        QDir parent = target.dir();
        if (parent.dirName() == QStringLiteral("hwmon")) parent.cdUp();
        // Unparented virtual registrations have no physical identity evidence.
        // Keeping their distinct nodes is safer than merging unrelated chips.
        if (parent.isRoot() || parent.dirName() == QStringLiteral("virtual") || parent.dirName() == QStringLiteral("devices")) {
            return QStringLiteral("hwmon:") + resolved + QLatin1Char(':') + driver;
        }
        return QStringLiteral("hwmon:") + parent.absolutePath() + QLatin1Char(':') + driver;
    }
    return QStringLiteral("hwmon:") + resolved + QLatin1Char(':') + driver;
}

bool under(const QString &path, const QString &parent)
{
    return !path.isEmpty() && !parent.isEmpty() && (path == parent || path.startsWith(parent + QLatin1Char('/')));
}

void thermalLimits(const QString &zone, RawSensorReading &reading, bool &truncated)
{
    static const QRegularExpression trip(QStringLiteral("^trip_point_([0-9]+)_type$"));
    for (const auto &name : entries(zone, truncated)) {
        const auto match = trip.match(name);
        if (!match.hasMatch()) continue;
        const auto type = readText(QDir(zone).filePath(name));
        qint64 value = 0;
        if (!type.valid || !temperature(readText(QDir(zone).filePath(QStringLiteral("trip_point_") + match.captured(1) + QStringLiteral("_temp"))), value)) continue;
        const auto better = [value](bool have, qint64 old) {
            return !have || (value > 0 && old <= 0) || ((value > 0) == (old > 0) && value < old);
        };
        if (type.text == QStringLiteral("critical") && better(reading.hasCritical, reading.criticalMilliC)) {
            reading.hasCritical = true;
            reading.criticalMilliC = value;
        } else if (type.text == QStringLiteral("hot") && better(reading.hasHigh, reading.highMilliC)) {
            reading.hasHigh = true;
            reading.highMilliC = value;
        }
    }
}

QJsonObject encodeReading(const RawSensorReading &r)
{
    return {{QStringLiteral("itemKey"), r.itemKey}, {QStringLiteral("driver"), r.driver},
            {QStringLiteral("label"), r.label}, {QStringLiteral("kind"), r.kind},
            {QStringLiteral("source"), r.source}, {QStringLiteral("available"), r.available},
            {QStringLiteral("rawValue"), QString::number(r.rawValue)}, {QStringLiteral("hasHigh"), r.hasHigh},
            {QStringLiteral("hasCritical"), r.hasCritical}, {QStringLiteral("highMilliC"), QString::number(r.highMilliC)},
            {QStringLiteral("criticalMilliC"), QString::number(r.criticalMilliC)}, {QStringLiteral("error"), r.error}};
}

bool decodeInteger(const QJsonValue &value, qint64 &result)
{
    if (!value.isString()) return false;
    bool ok = false;
    const QString text = value.toString();
    result = text.toLongLong(&ok);
    return ok && QString::number(result) == text;
}
}

SensorSnapshot SensorProbe::collect(const QString &hwmonRoot, const QString &thermalRoot)
{
    SensorSnapshot result;
    QSet<QString> seenChips;
    QSet<QString> seenInputs;
    QSet<QString> seenIds;
    QSet<QString> coveredZones;
    QHash<QString, QString> zones;
    static const QRegularExpression zoneName(QStringLiteral("^thermal_zone[0-9]+$"));
    static const QRegularExpression chipName(QStringLiteral("^hwmon[0-9]+$"));
    static const QRegularExpression channelName(QStringLiteral("^((temp|fan)([1-9][0-9]*))_(input|label|fault|enable)$"));
    const bool hwmonExists = QDir(hwmonRoot).exists();
    const bool thermalExists = QDir(thermalRoot).exists();
    if (!hwmonExists && !thermalExists) {
        result.error = QStringLiteral("Linux sensor interfaces are unavailable");
        return result;
    }
    for (const auto &name : entries(thermalRoot, result.truncated)) {
        if (!zoneName.match(name).hasMatch()) continue;
        const QString zone = QDir(thermalRoot).filePath(name);
        const QString real = QFileInfo(zone).canonicalFilePath();
        if (!real.isEmpty()) zones.insert(real, zone);
    }
    const auto append = [&result, &seenIds](RawSensorReading reading) {
        if (seenIds.contains(reading.itemKey)) return;
        if (result.readings.size() >= maximumReadings) { result.truncated = true; return; }
        seenIds.insert(reading.itemKey);
        result.readings.append(std::move(reading));
    };
    for (const auto &name : entries(hwmonRoot, result.truncated)) {
        if (result.readings.size() >= maximumReadings) { result.truncated = true; break; }
        if (!chipName.match(name).hasMatch()) continue;
        const QString chip = QDir(hwmonRoot).filePath(name);
        const QString resolved = QFileInfo(chip).canonicalFilePath();
        if (resolved.isEmpty() || seenChips.contains(resolved)) continue;
        seenChips.insert(resolved);
        QString driver = cleanLabel(readText(QDir(chip).filePath(QStringLiteral("name"))).text);
        if (driver.isEmpty()) driver = QStringLiteral("hwmon");
        const QString identity = physicalIdentity(chip, driver);
        if (identity.isEmpty()) continue;
        const int chipStart = result.readings.size();
        for (const QString &directory : {chip, QDir(chip).filePath(QStringLiteral("device"))}) {
            QMap<QString, QString> channels;
            for (const auto &attribute : entries(directory, result.truncated)) {
                const auto match = channelName.match(attribute);
                if (match.hasMatch()) channels.insert(match.captured(1), match.captured(2));
            }
            for (auto it = channels.cbegin(); it != channels.cend(); ++it) {
                if (result.readings.size() >= maximumReadings) { result.truncated = true; break; }
                const QString input = QDir(directory).filePath(it.key() + QStringLiteral("_input"));
                const QString actualInput = QFileInfo(input).canonicalFilePath();
                const QString id = identity + QLatin1Char(':') + it.key();
                if (seenIds.contains(id) || (!actualInput.isEmpty() && seenInputs.contains(actualInput))) continue;
                RawSensorReading reading;
                reading.itemKey = id;
                reading.driver = driver;
                reading.kind = it.value() == QStringLiteral("temp") ? QStringLiteral("temperature") : QStringLiteral("fan");
                reading.label = cleanLabel(readText(QDir(directory).filePath(it.key() + QStringLiteral("_label"))).text);
                if (reading.label.isEmpty()) reading.label = (reading.kind == QStringLiteral("fan") ? QStringLiteral("Fan ") : QStringLiteral("Temp ")) + it.key().mid(it.value().size());
                reading.source = input;
                readValue(directory, it.key(), reading);
                if (reading.kind == QStringLiteral("temperature")) readLimits(directory, it.key(), reading);
                if (reading.available && reading.kind == QStringLiteral("temperature")) {
                    if (!actualInput.isEmpty()) seenInputs.insert(actualInput);
                    for (auto zone = zones.cbegin(); zone != zones.cend(); ++zone) {
                        if (under(resolved, zone.key())) coveredZones.insert(zone.key());
                    }
                }
                append(std::move(reading));
            }
        }
        QVector<int> temperatures;
        for (int i = chipStart; i < result.readings.size(); ++i) {
            if (result.readings[i].kind == QStringLiteral("temperature")) temperatures.append(i);
        }
        // A proven one-channel mirror can inherit the matching zone's trip
        // limits; never spread one zone's limits over ambiguous channels.
        if (temperatures.size() == 1 && !result.truncated) {
            auto &reading = result.readings[temperatures.first()];
            const QString actualInput = QFileInfo(reading.source).canonicalFilePath();
            QSet<QString> associated;
            for (auto zone = zones.cbegin(); zone != zones.cend(); ++zone) {
                const QString zoneInput = QFileInfo(QDir(zone.value()).filePath(QStringLiteral("temp"))).canonicalFilePath();
                if (under(resolved, zone.key()) || (!actualInput.isEmpty() && actualInput == zoneInput)) associated.insert(zone.key());
            }
            if (associated.size() == 1) {
                RawSensorReading limits;
                thermalLimits(zones.value(*associated.cbegin()), limits, result.truncated);
                if (!reading.hasHigh && limits.hasHigh) { reading.hasHigh = true; reading.highMilliC = limits.highMilliC; }
                if (!reading.hasCritical && limits.hasCritical) { reading.hasCritical = true; reading.criticalMilliC = limits.criticalMilliC; }
            }
        }
    }
    QStringList zonePaths = zones.keys();
    std::sort(zonePaths.begin(), zonePaths.end());
    for (const auto &resolved : zonePaths) {
        if (result.readings.size() >= maximumReadings) { result.truncated = true; break; }
        const QString zone = zones.value(resolved);
        const QString input = QDir(zone).filePath(QStringLiteral("temp"));
        const QString actualInput = QFileInfo(input).canonicalFilePath();
        if (coveredZones.contains(resolved) || (!actualInput.isEmpty() && seenInputs.contains(actualInput))) continue;
        RawSensorReading reading;
        reading.itemKey = QStringLiteral("thermal:") + resolved + QStringLiteral(":temp");
        reading.driver = cleanLabel(readText(QDir(zone).filePath(QStringLiteral("type"))).text);
        if (reading.driver.isEmpty()) reading.driver = QStringLiteral("thermal");
        reading.label = QStringLiteral("Temperature");
        reading.kind = QStringLiteral("temperature");
        reading.source = input;
        reading.available = temperature(readText(input), reading.rawValue);
        if (!reading.available) reading.error = QStringLiteral("Thermal zone reading is missing, inaccessible or invalid");
        thermalLimits(zone, reading, result.truncated);
        append(std::move(reading));
    }
    std::sort(result.readings.begin(), result.readings.end(), [](const auto &a, const auto &b) { return a.itemKey < b.itemKey; });
    return result;
}

QByteArray SensorProbe::encode(const SensorSnapshot &inventory)
{
    QJsonArray readings;
    for (const auto &r : inventory.readings) readings.append(encodeReading(r));
    return QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("readings"), readings},
                                    {QStringLiteral("error"), inventory.error}, {QStringLiteral("truncated"), inventory.truncated}})
        .toJson(QJsonDocument::Compact);
}

bool SensorProbe::decode(const QByteArray &payload, SensorSnapshot &inventory, QString &error)
{
    error.clear();
    if (payload.isEmpty() || payload.size() > outputLimit) { error = QStringLiteral("Sensor probe output is empty or oversized"); return false; }
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) { error = QStringLiteral("Sensor probe returned malformed JSON"); return false; }
    const auto object = document.object();
    if (object.size() != 4 || !object.value(QStringLiteral("version")).isDouble()
        || object.value(QStringLiteral("version")).toDouble() != 1 || !object.value(QStringLiteral("readings")).isArray()
        || !object.value(QStringLiteral("error")).isString() || !object.value(QStringLiteral("truncated")).isBool()) {
        error = QStringLiteral("Sensor probe returned an unsupported protocol"); return false;
    }
    SensorSnapshot decoded;
    decoded.error = object.value(QStringLiteral("error")).toString();
    decoded.truncated = object.value(QStringLiteral("truncated")).toBool();
    const auto readings = object.value(QStringLiteral("readings")).toArray();
    if (readings.size() > maximumReadings) { error = QStringLiteral("Sensor probe returned too many readings"); return false; }
    QSet<QString> ids;
    for (const auto &value : readings) {
        if (!value.isObject()) { error = QStringLiteral("Sensor probe returned an invalid reading"); return false; }
        const auto item = value.toObject();
        RawSensorReading r;
        const QStringList strings{QStringLiteral("itemKey"), QStringLiteral("driver"), QStringLiteral("label"),
                                  QStringLiteral("kind"), QStringLiteral("source"), QStringLiteral("error")};
        if (item.size() != 12) { error = QStringLiteral("Sensor probe reading is incomplete"); return false; }
        for (const auto &key : strings) {
            if (!item.value(key).isString() || item.value(key).toString().size() > 4096) { error = QStringLiteral("Sensor probe text field is invalid"); return false; }
        }
        if (!item.value(QStringLiteral("available")).isBool() || !item.value(QStringLiteral("hasHigh")).isBool()
            || !item.value(QStringLiteral("hasCritical")).isBool()
            || !decodeInteger(item.value(QStringLiteral("rawValue")), r.rawValue)
            || !decodeInteger(item.value(QStringLiteral("highMilliC")), r.highMilliC)
            || !decodeInteger(item.value(QStringLiteral("criticalMilliC")), r.criticalMilliC)) {
            error = QStringLiteral("Sensor probe flags or numbers are invalid"); return false;
        }
        r.itemKey = item.value(QStringLiteral("itemKey")).toString();
        r.driver = item.value(QStringLiteral("driver")).toString();
        r.label = item.value(QStringLiteral("label")).toString();
        r.kind = item.value(QStringLiteral("kind")).toString();
        r.source = item.value(QStringLiteral("source")).toString();
        r.error = item.value(QStringLiteral("error")).toString();
        r.available = item.value(QStringLiteral("available")).toBool();
        r.hasHigh = item.value(QStringLiteral("hasHigh")).toBool();
        r.hasCritical = item.value(QStringLiteral("hasCritical")).toBool();
        if (r.itemKey.isEmpty() || ids.contains(r.itemKey) || (r.kind != QStringLiteral("temperature") && r.kind != QStringLiteral("fan"))) {
            error = QStringLiteral("Sensor probe identity or kind is invalid"); return false;
        }
        ids.insert(r.itemKey);
        decoded.readings.append(std::move(r));
    }
    inventory = std::move(decoded);
    return true;
}
