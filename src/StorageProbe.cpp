#include "StorageProbe.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

namespace {
QJsonObject encodeVolume(const RawStorageVolume &raw)
{
    return {{QStringLiteral("valid"), raw.valid}, {QStringLiteral("ready"), raw.ready},
            {QStringLiteral("readOnly"), raw.readOnly}, {QStringLiteral("mountPoint"), raw.mountPoint},
            {QStringLiteral("device"), QString::fromLatin1(raw.device.toBase64())},
            {QStringLiteral("fileSystemType"), QString::fromLatin1(raw.fileSystemType.toBase64())},
            {QStringLiteral("subvolume"), QString::fromLatin1(raw.subvolume.toBase64())},
            {QStringLiteral("totalBytes"), QString::number(raw.totalBytes)},
            {QStringLiteral("freeBytes"), QString::number(raw.freeBytes)},
            {QStringLiteral("availableBytes"), QString::number(raw.availableBytes)},
            {QStringLiteral("error"), raw.error}};
}

bool decodeBytes(const QJsonValue &value, QByteArray &bytes)
{
    if (!value.isString()) return false;
    const QString text = value.toString();
    const auto encoded = text.toLatin1();
    if (QString::fromLatin1(encoded) != text) return false;
    const auto decoded = QByteArray::fromBase64Encoding(encoded, QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded || decoded.decoded.toBase64() != encoded) return false;
    bytes = decoded.decoded;
    return true;
}

bool decodeCount(const QJsonValue &value, qint64 &count)
{
    if (!value.isString()) return false;
    const QString text = value.toString();
    bool ok = false;
    count = text.toLongLong(&ok, 10);
    return ok && QString::number(count) == text;
}

bool decodeVolume(const QJsonValue &value, RawStorageVolume &raw)
{
    if (!value.isObject()) return false;
    const QJsonObject object = value.toObject();
    if (object.size() != 11 || !object.value(QStringLiteral("valid")).isBool()
        || !object.value(QStringLiteral("ready")).isBool()
        || !object.value(QStringLiteral("readOnly")).isBool()
        || !object.value(QStringLiteral("mountPoint")).isString()
        || !object.value(QStringLiteral("error")).isString()) return false;
    raw.valid = object.value(QStringLiteral("valid")).toBool();
    raw.ready = object.value(QStringLiteral("ready")).toBool();
    raw.readOnly = object.value(QStringLiteral("readOnly")).toBool();
    raw.mountPoint = object.value(QStringLiteral("mountPoint")).toString();
    raw.error = object.value(QStringLiteral("error")).toString();
    return decodeBytes(object.value(QStringLiteral("device")), raw.device)
        && decodeBytes(object.value(QStringLiteral("fileSystemType")), raw.fileSystemType)
        && decodeBytes(object.value(QStringLiteral("subvolume")), raw.subvolume)
        && decodeCount(object.value(QStringLiteral("totalBytes")), raw.totalBytes)
        && decodeCount(object.value(QStringLiteral("freeBytes")), raw.freeBytes)
        && decodeCount(object.value(QStringLiteral("availableBytes")), raw.availableBytes);
}
}

QByteArray StorageProbe::encode(const RawStoragePair &volumes)
{
    return QJsonDocument(QJsonObject{{QStringLiteral("version"), 1},
                                    {QStringLiteral("system"), encodeVolume(volumes.system)},
                                    {QStringLiteral("home"), encodeVolume(volumes.home)}})
        .toJson(QJsonDocument::Compact);
}

bool StorageProbe::decode(const QByteArray &payload, RawStoragePair &volumes, QString &error)
{
    error.clear();
    if (payload.isEmpty() || payload.size() > outputLimit) {
        error = QStringLiteral("Storage probe output is empty or exceeds the supported limit");
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        error = QStringLiteral("Storage probe returned malformed JSON");
        return false;
    }
    const QJsonObject object = document.object();
    const auto version = object.value(QStringLiteral("version"));
    RawStoragePair decoded;
    if (object.size() != 3 || !version.isDouble() || version.toDouble() != 1.0
        || !decodeVolume(object.value(QStringLiteral("system")), decoded.system)
        || !decodeVolume(object.value(QStringLiteral("home")), decoded.home)) {
        error = QStringLiteral("Storage probe returned an unsupported or incomplete protocol");
        return false;
    }
    volumes = decoded;
    return true;
}
