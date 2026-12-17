#include "WorkspaceProbe.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSysInfo>

#include <cerrno>
#include <limits>
#include <pwd.h>
#include <time.h>
#include <unistd.h>
#include <vector>

namespace {
bool unsignedDecimal(const QByteArray &text, qint64 &value)
{
    if (text.isEmpty()) return false;
    for (const char character : text) if (character < '0' || character > '9') return false;
    bool ok = false;
    value = text.toLongLong(&ok, 10);
    return ok;
}

bool fixedSeconds(const QByteArray &text, qint64 &whole)
{
    const int dot = text.indexOf('.');
    if (dot < 0) return unsignedDecimal(text, whole);
    if (dot == 0 || dot == text.size() - 1 || text.indexOf('.', dot + 1) >= 0) return false;
    qint64 ignored = 0;
    // Fraction digits are checked without converting to an integer; a valid
    // fraction can contain more digits than fit in qint64.
    for (const char digit : text.mid(dot + 1)) if (digit < '0' || digit > '9') return false;
    Q_UNUSED(ignored)
    return unsignedDecimal(text.left(dot), whole);
}

bool canonicalCount(const QJsonValue &value, qint64 &count)
{
    if (!value.isString()) return false;
    const QString text = value.toString();
    bool ok = false;
    count = text.toLongLong(&ok, 10);
    return ok && QString::number(count) == text;
}

bool protocolText(const QJsonValue &value, QString &text, int maximumLength)
{
    if (!value.isString()) return false;
    text = value.toString();
    return text.size() <= maximumLength && WorkspaceProbe::cleanText(text, maximumLength) == text;
}
}

QString WorkspaceProbe::cleanText(const QString &text, int maximumLength)
{
    if (maximumLength <= 0) return {};
    maximumLength = qMin(maximumLength, 4096);
    QString result;
    result.reserve(qMin(text.size(), qsizetype(maximumLength + 1)));
    for (const QChar character : text) {
        if (result.size() > maximumLength) break;
        const auto category = character.category();
        result.append(category == QChar::Other_Control || category == QChar::Separator_Line
                      || category == QChar::Separator_Paragraph ? QChar(' ') : character);
    }
    result = result.trimmed();
    if (result.size() > maximumLength) {
        int end = maximumLength;
        if (end > 0 && result.at(end - 1).isHighSurrogate() && result.at(end).isLowSurrogate()) --end;
        result.truncate(end);
        result = result.trimmed();
    }
    return result;
}

WorkspaceProbe::AccountNames WorkspaceProbe::accountNames(const QString &login, const QString &gecos)
{
    AccountNames names;
    names.username = cleanText(login);
    names.displayName = cleanText(gecos.section(QLatin1Char(','), 0, 0));
    if (names.displayName.isEmpty()) names.displayName = names.username;
    return names;
}

bool WorkspaceProbe::parseUptime(const QByteArray &contents, qint64 &seconds, QString &error)
{
    seconds = 0;
    error.clear();
    const auto fields = contents.simplified().split(' ');
    qint64 parsed = 0, idle = 0;
    if (contents.isEmpty() || contents.size() > 4096 || fields.size() != 2
        || !fixedSeconds(fields.at(0), parsed) || !fixedSeconds(fields.at(1), idle)) {
        error = QStringLiteral("System uptime is not a valid nonnegative value");
        return false;
    }
    // The idle field is summed across CPUs and can exceed the first field.
    seconds = parsed;
    return true;
}

WorkspaceSnapshot WorkspaceProbe::collect()
{
    WorkspaceSnapshot snapshot;
    snapshot.userDetail = QStringLiteral("Effective Linux account lookup unavailable");
    const uid_t effectiveUid = ::geteuid();
    const long suggested = ::sysconf(_SC_GETPW_R_SIZE_MAX);
    std::size_t size = suggested > 0 ? static_cast<std::size_t>(suggested) : 4096;
    size = qBound<std::size_t>(1024, size, 65536);
    for (;;) {
        std::vector<char> buffer(size);
        passwd record{};
        passwd *result = nullptr;
        const int status = ::getpwuid_r(effectiveUid, &record, buffer.data(), buffer.size(), &result);
        if (status == ERANGE && size < 65536) {
            size = qMin<std::size_t>(size * 2, 65536);
            continue;
        }
        if (status == 0 && result && record.pw_uid == effectiveUid) {
            const auto names = accountNames(QString::fromLocal8Bit(record.pw_name ? record.pw_name : ""),
                                            QString::fromLocal8Bit(record.pw_gecos ? record.pw_gecos : ""));
            if (!names.username.isEmpty() && !names.displayName.isEmpty()) {
                snapshot.userAvailable = true;
                snapshot.username = names.username;
                snapshot.displayName = names.displayName;
                snapshot.userDetail = QStringLiteral("Current effective Linux account; display name uses the first account comment field or login name");
            }
        } else if (status == ERANGE) {
            snapshot.userDetail = QStringLiteral("Effective account lookup exceeds the supported buffer limit");
        }
        break;
    }

    snapshot.deviceName = cleanText(QSysInfo::machineHostName());
    snapshot.deviceAvailable = !snapshot.deviceName.isEmpty();
    snapshot.deviceDetail = snapshot.deviceAvailable
        ? QStringLiteral("Host name reported by this Linux system")
        : QStringLiteral("This Linux system did not report a host name");

    timespec boot{};
    if (::clock_gettime(CLOCK_BOOTTIME, &boot) == 0 && boot.tv_sec >= 0
        && static_cast<quint64>(boot.tv_sec) <= static_cast<quint64>(std::numeric_limits<qint64>::max())
        && boot.tv_nsec >= 0 && boot.tv_nsec < 1000000000L) {
        snapshot.uptimeAvailable = true;
        snapshot.uptimeSeconds = static_cast<qint64>(boot.tv_sec);
        snapshot.uptimeDetail = QStringLiteral("System uptime from CLOCK_BOOTTIME, including time spent suspended");
    } else {
        QFile file(QStringLiteral("/proc/uptime"));
        QString error;
        qint64 seconds = 0;
        if (file.open(QIODevice::ReadOnly) && parseUptime(file.read(4097), seconds, error)) {
            snapshot.uptimeAvailable = true;
            snapshot.uptimeSeconds = seconds;
            snapshot.uptimeDetail = QStringLiteral("System uptime from /proc/uptime, including time spent suspended");
        } else {
            snapshot.uptimeDetail = QStringLiteral("System uptime unavailable from the boot clock and procfs");
        }
    }
    return snapshot;
}

QByteArray WorkspaceProbe::encode(const WorkspaceSnapshot &snapshot)
{
    const QJsonObject user{{QStringLiteral("available"), snapshot.userAvailable},
                           {QStringLiteral("displayName"), snapshot.userAvailable ? snapshot.displayName : QString()},
                           {QStringLiteral("username"), snapshot.userAvailable ? snapshot.username : QString()},
                           {QStringLiteral("detail"), snapshot.userDetail}};
    const QJsonObject device{{QStringLiteral("available"), snapshot.deviceAvailable},
                             {QStringLiteral("name"), snapshot.deviceAvailable ? snapshot.deviceName : QString()},
                             {QStringLiteral("detail"), snapshot.deviceDetail}};
    const QJsonObject uptime{{QStringLiteral("available"), snapshot.uptimeAvailable},
                             {QStringLiteral("seconds"), QString::number(snapshot.uptimeAvailable ? snapshot.uptimeSeconds : 0)},
                             {QStringLiteral("detail"), snapshot.uptimeDetail}};
    return QJsonDocument(QJsonObject{{QStringLiteral("version"), 1}, {QStringLiteral("user"), user},
                                    {QStringLiteral("device"), device}, {QStringLiteral("uptime"), uptime}})
        .toJson(QJsonDocument::Compact);
}

bool WorkspaceProbe::decode(const QByteArray &payload, WorkspaceSnapshot &snapshot, QString &error)
{
    error.clear();
    if (payload.isEmpty() || payload.size() > outputLimit) {
        error = QStringLiteral("Workspace probe output is empty or oversized"); return false;
    }
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(payload, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) {
        error = QStringLiteral("Workspace probe returned malformed JSON"); return false;
    }
    const auto root = document.object();
    const auto version = root.value(QStringLiteral("version"));
    const auto userValue = root.value(QStringLiteral("user"));
    const auto deviceValue = root.value(QStringLiteral("device"));
    const auto uptimeValue = root.value(QStringLiteral("uptime"));
    if (root.size() != 4 || !version.isDouble() || version.toDouble() != 1.0
        || !userValue.isObject() || !deviceValue.isObject() || !uptimeValue.isObject()) {
        error = QStringLiteral("Workspace probe returned an unsupported protocol"); return false;
    }
    const auto user = userValue.toObject(), device = deviceValue.toObject(), uptime = uptimeValue.toObject();
    WorkspaceSnapshot result;
    if (user.size() != 4 || device.size() != 3 || uptime.size() != 3
        || !user.value(QStringLiteral("available")).isBool()
        || !device.value(QStringLiteral("available")).isBool()
        || !uptime.value(QStringLiteral("available")).isBool()
        || !protocolText(user.value(QStringLiteral("displayName")), result.displayName, textLimit)
        || !protocolText(user.value(QStringLiteral("username")), result.username, textLimit)
        || !protocolText(user.value(QStringLiteral("detail")), result.userDetail, detailLimit)
        || !protocolText(device.value(QStringLiteral("name")), result.deviceName, textLimit)
        || !protocolText(device.value(QStringLiteral("detail")), result.deviceDetail, detailLimit)
        || !canonicalCount(uptime.value(QStringLiteral("seconds")), result.uptimeSeconds)
        || !protocolText(uptime.value(QStringLiteral("detail")), result.uptimeDetail, detailLimit)) {
        error = QStringLiteral("Workspace probe returned invalid fields or values"); return false;
    }
    result.userAvailable = user.value(QStringLiteral("available")).toBool();
    result.deviceAvailable = device.value(QStringLiteral("available")).toBool();
    result.uptimeAvailable = uptime.value(QStringLiteral("available")).toBool();
    if ((result.userAvailable && (result.username.isEmpty() || result.displayName.isEmpty()))
        || (result.deviceAvailable && result.deviceName.isEmpty()) || result.uptimeSeconds < 0
        || (!result.userAvailable && (!result.username.isEmpty() || !result.displayName.isEmpty()))
        || (!result.deviceAvailable && !result.deviceName.isEmpty())
        || (!result.uptimeAvailable && result.uptimeSeconds != 0)) {
        error = QStringLiteral("Workspace probe availability is inconsistent with its data"); return false;
    }
    snapshot = result;
    return true;
}
