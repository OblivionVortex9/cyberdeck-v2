#include "GnomeActivation.h"

#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <cmath>
#include <unistd.h>

namespace GnomeActivation {
namespace {
using InstallManager::Options;
using InstallManager::Result;
const QString shellBus=QStringLiteral("org.gnome.Shell"), shellPath=QStringLiteral("/org/gnome/Shell"), shellInterface=QStringLiteral("org.gnome.Shell.Extensions");
const QString bridgeBus=QStringLiteral("org.desktopmonitor.CyberdeckV2.Gnome"), bridgePath=QStringLiteral("/org/desktopmonitor/CyberdeckV2/Gnome");
const auto privateMode=QFile::ReadOwner|QFile::WriteOwner;
const auto modeMask=privateMode|QFile::ExeOwner|QFile::ReadGroup|QFile::WriteGroup|QFile::ExeGroup|QFile::ReadOther|QFile::WriteOther|QFile::ExeOther;
constexpr int maximumBytes=262144, attempts=25;
struct Preferences { bool existed=false, enabled=false; QByteArray bytes; };
struct Receipt {
    QString state; Preferences previous; bool previousEnableKnown=false, previousEnabled=false, introducedEnable=false;
    QString retryHash; int version=2; bool bridgeOnly=false;
};
Result fail(const QString &message) { return {false,message}; }
QString digest(const QByteArray &bytes) { return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()); }
QByteArray enabledPreferences() { return QJsonDocument(QJsonObject{{QStringLiteral("schemaVersion"),1},{QStringLiteral("enabled"),true}}).toJson(); }
QString safeFile(const QString &path)
{
    if (!QDir::isAbsolutePath(path) || QDir::cleanPath(path)!=path) return QStringLiteral("Unsafe GNOME activation path.");
    QString current=QStringLiteral("/"); const auto parts=path.split(QLatin1Char('/'),Qt::SkipEmptyParts);
    for (int i=0;i<parts.size();++i) {
        current=QDir(current).filePath(parts[i]); const QFileInfo info(current);
        if (info.isSymLink()) return QStringLiteral("Refusing GNOME activation symlink: %1").arg(current);
        if (!info.exists()) continue;
        if (i+1==parts.size()) {
            if (!info.isFile() || info.ownerId()!=uint(geteuid())) return QStringLiteral("GNOME activation requires current-user regular files: %1").arg(current);
        } else if (!info.isDir()) return QStringLiteral("Unexpected GNOME activation parent: %1").arg(current);
    }
    return {};
}
Result read(const QString &path,QByteArray *bytes,bool missing=false,bool privateFile=true)
{
    const auto error=safeFile(path); if (!error.isEmpty()) return fail(error);
    if (!QFileInfo::exists(path) && missing) { bytes->clear(); return {true,{}}; }
    if (privateFile && (QFile::permissions(path)&modeMask)!=privateMode) return fail(QStringLiteral("Private GNOME activation file permissions changed: %1").arg(path));
    QFile file(path); if (!file.open(QIODevice::ReadOnly)) return fail(QStringLiteral("Cannot read GNOME activation file: %1").arg(path));
    *bytes=file.read(maximumBytes+1);
    return file.error()==QFileDevice::NoError && bytes->size()<=maximumBytes ? Result{true,{}} : fail(QStringLiteral("GNOME activation file exceeds its supported limit."));
}
Result write(const QString &path,const QByteArray &bytes,bool executableEntry=false)
{
    if (bytes.size()>maximumBytes) return fail(QStringLiteral("GNOME activation state exceeds its supported limit."));
    const auto error=safeFile(path); if (!error.isEmpty()) return fail(error);
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return fail(QStringLiteral("Cannot create GNOME activation directory."));
    QSaveFile file(path); file.setDirectWriteFallback(false);
    const auto mode=executableEntry ? privateMode|QFile::ReadGroup|QFile::ReadOther : privateMode;
    // Qt 6.4 commit() can miss buffered flush errors; check before publishing.
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(mode) || file.write(bytes)!=bytes.size() || !file.flush() || !file.commit())
        return fail(QStringLiteral("Cannot atomically save GNOME activation state: %1").arg(path));
    return {true,{}};
}
bool parsePreferences(const QByteArray &bytes,bool *enabled)
{
    if (bytes.size()>16384) return false;
    QJsonParseError error; const auto object=QJsonDocument::fromJson(bytes,&error).object();
    if (error.error!=QJsonParseError::NoError || object.size()!=2 || !object.value(QStringLiteral("schemaVersion")).isDouble()
        || object.value(QStringLiteral("schemaVersion")).toDouble()!=1 || !object.value(QStringLiteral("enabled")).isBool()) return false;
    *enabled=object.value(QStringLiteral("enabled")).toBool(); return true;
}
Result preferences(const Options &o,Preferences *prefs)
{
    auto result=read(preferencesPath(o.configHome),&prefs->bytes,true); if (!result.ok) return result;
    prefs->existed=QFileInfo::exists(preferencesPath(o.configHome));
    if (prefs->existed && !parsePreferences(prefs->bytes,&prefs->enabled)) return fail(QStringLiteral("GNOME taskbar preference is not the supported strict document; it was preserved."));
    return {true,{}};
}
QString argument(QString value)
{
    value.replace(QStringLiteral("%"),QStringLiteral("%%")); value.replace(QStringLiteral("\\"),QStringLiteral("\\\\"));
    value.replace(QStringLiteral("\""),QStringLiteral("\\\"")); value.replace(QStringLiteral("`"),QStringLiteral("\\`")); value.replace(QStringLiteral("$"),QStringLiteral("\\$"));
    QString quoted=QStringLiteral("\"")+value+QStringLiteral("\"");
    return quoted.replace(QStringLiteral("\\"),QStringLiteral("\\\\"));
}
QByteArray retryEntry(const Options &o,bool bridgeOnly=false)
{
    return QStringLiteral("[Desktop Entry]\nType=Application\nVersion=1.0\nName=Cyberdeck v2 GNOME activation\nNoDisplay=true\nOnlyShowIn=GNOME;\nTerminal=false\nExec=/usr/bin/env --chdir %1 -- ./desktop-monitor-manage %5 --prefix %2 --data-home %3 --config-home %4\n")
        .arg(argument(QDir(o.prefix).filePath(QStringLiteral("bin"))),argument(o.prefix),argument(o.dataHome),argument(o.configHome),bridgeOnly ? QStringLiteral("activate-gnome-bridge") : QStringLiteral("activate-gnome")).toUtf8();
}
Result saveReceipt(const Options &o,const Receipt &r)
{
    const QJsonObject object{{QStringLiteral("schemaVersion"),2},{QStringLiteral("bridgeOnly"),r.bridgeOnly},{QStringLiteral("prefix"),o.prefix},{QStringLiteral("dataHome"),o.dataHome},
        {QStringLiteral("configHome"),o.configHome},{QStringLiteral("uuid"),InstallManager::gnomeExtensionId()},{QStringLiteral("state"),r.state},
        {QStringLiteral("previousPrefsExisted"),r.previous.existed},{QStringLiteral("previousPrefsBase64"),QString::fromLatin1(r.previous.bytes.toBase64())},
        {QStringLiteral("prefsHash"),digest(r.bridgeOnly ? r.previous.bytes : enabledPreferences())},{QStringLiteral("previousEnableKnown"),r.previousEnableKnown},
        {QStringLiteral("previousEnabled"),r.previousEnabled},{QStringLiteral("introducedEnable"),r.introducedEnable},{QStringLiteral("retryHash"),r.retryHash},
        {QStringLiteral("installedVersion"),r.version}};
    return write(receiptPath(o.prefix),QJsonDocument(object).toJson());
}
Result loadReceipt(const Options &o,Receipt *r)
{
    QByteArray bytes; auto result=read(receiptPath(o.prefix),&bytes); if (!result.ok) return result;
    QJsonParseError error; const auto object=QJsonDocument::fromJson(bytes,&error).object();
    const int schema=object.value(QStringLiteral("schemaVersion")).toInt();
    r->bridgeOnly=schema==2 && object.value(QStringLiteral("bridgeOnly")).toBool();
    for (const auto &name : {QStringLiteral("previousPrefsExisted"),QStringLiteral("previousEnableKnown"),QStringLiteral("previousEnabled"),QStringLiteral("introducedEnable")})
        if (!object.value(name).isBool()) return fail(QStringLiteral("GNOME activation receipt contains invalid boolean ownership fields."));
    for (const auto &name : {QStringLiteral("prefix"),QStringLiteral("dataHome"),QStringLiteral("configHome"),QStringLiteral("uuid"),QStringLiteral("state"),
         QStringLiteral("previousPrefsBase64"),QStringLiteral("prefsHash"),QStringLiteral("retryHash")})
        if (!object.value(name).isString()) return fail(QStringLiteral("GNOME activation receipt contains invalid path/hash fields."));
    r->state=object.value(QStringLiteral("state")).toString(); r->previous.existed=object.value(QStringLiteral("previousPrefsExisted")).toBool();
    const auto encoded=object.value(QStringLiteral("previousPrefsBase64")).toString().toLatin1(); r->previous.bytes=QByteArray::fromBase64(encoded);
    r->previousEnableKnown=object.value(QStringLiteral("previousEnableKnown")).toBool(); r->previousEnabled=object.value(QStringLiteral("previousEnabled")).toBool();
    r->introducedEnable=object.value(QStringLiteral("introducedEnable")).toBool(); r->retryHash=object.value(QStringLiteral("retryHash")).toString(); r->version=object.value(QStringLiteral("installedVersion")).toInt();
    if (error.error!=QJsonParseError::NoError || object.size()!=(schema==1 ? 14 : 15) || (schema!=1 && schema!=2)
        || (schema==2 && !object.value(QStringLiteral("bridgeOnly")).isBool())
        || object.value(QStringLiteral("prefix")).toString()!=o.prefix || object.value(QStringLiteral("dataHome")).toString()!=o.dataHome
        || object.value(QStringLiteral("configHome")).toString()!=o.configHome || object.value(QStringLiteral("uuid")).toString()!=InstallManager::gnomeExtensionId()
        || !QStringList{QStringLiteral("prepared"),QStringLiteral("pending-login"),QStringLiteral("applied"),QStringLiteral("reverting")}.contains(r->state)
        || object.value(QStringLiteral("prefsHash")).toString()!=digest(r->bridgeOnly ? r->previous.bytes : enabledPreferences()) || r->previous.bytes.toBase64()!=encoded
        || (!r->previous.existed && !r->previous.bytes.isEmpty()) || (r->previous.existed && !parsePreferences(r->previous.bytes,&r->previous.enabled))
        || (r->introducedEnable && (!r->previousEnableKnown || r->previousEnabled)) || (!r->previousEnableKnown && r->previousEnabled)
        || !object.value(QStringLiteral("installedVersion")).isDouble() || object.value(QStringLiteral("installedVersion")).toDouble()!=r->version || r->version<2
        || (!r->retryHash.isEmpty() && r->retryHash!=digest(retryEntry(o,r->bridgeOnly))))
        return fail(QStringLiteral("Invalid GNOME activation receipt or mismatched roots; it was preserved."));
    return {true,{}};
}
Result verifyRetry(const Options &o,const Receipt &r)
{
    const auto path=retryAutostartPath(o.configHome); QByteArray bytes; auto result=read(path,&bytes,true,false); if (!result.ok) return result;
    const auto normalMode=privateMode|QFile::ReadGroup|QFile::ReadOther;
    if (QFileInfo::exists(path) && (r.retryHash.isEmpty() || digest(bytes)!=r.retryHash || (QFile::permissions(path)&modeMask)!=normalMode))
        return fail(QStringLiteral("GNOME retry launcher was modified or is unowned; it was preserved."));
    return {true,{}};
}
Result removeRetry(const Options &o,const Receipt &r)
{
    auto result=verifyRetry(o,r); if (!result.ok) return result;
    const auto path=retryAutostartPath(o.configHome);
    return !QFileInfo::exists(path) || QFile::remove(path) ? Result{true,{}} : fail(QStringLiteral("Cannot remove owned GNOME retry launcher."));
}
QVariant unwrap(const QVariant &value) { return value.metaType()==QMetaType::fromType<QDBusVariant>() ? qvariant_cast<QDBusVariant>(value).variant() : value; }
QVariantMap dictionary(const QVariant &value)
{
    const auto unwrapped=unwrap(value); QVariantMap map;
    if (unwrapped.metaType()==QMetaType::fromType<QDBusArgument>()) map=qdbus_cast<QVariantMap>(unwrapped);
    else map=unwrapped.toMap();
    for (auto it=map.begin();it!=map.end();++it) it.value()=unwrap(it.value());
    return map;
}
QDBusMessage call(const QString &bus,const QString &path,const QString &interface,const QString &method,const QVariantList &args={})
{
    auto query=QDBusMessage::createMethodCall(bus,path,interface,method); query.setAutoStartService(false); query.setArguments(args);
    return QDBusConnection::sessionBus().call(query,QDBus::Block,1000);
}
bool ownedBus(const QString &name)
{
    const auto reply=call(QStringLiteral("org.freedesktop.DBus"),QStringLiteral("/org/freedesktop/DBus"),QStringLiteral("org.freedesktop.DBus"),QStringLiteral("GetConnectionUnixUser"),{name});
    bool ok=false; const auto uid=reply.arguments().size()==1 ? reply.arguments()[0].toULongLong(&ok) : 0;
    return reply.type()==QDBusMessage::ReplyMessage && ok && uid==quint64(geteuid());
}
bool number(const QVariant &value,int *result)
{
    if (value.metaType()==QMetaType::fromType<bool>()) return false;
    bool ok=false; const auto n=value.toDouble(&ok);
    if (!ok || !std::isfinite(n) || n<0 || n>100000 || std::floor(n)!=n) return false;
    *result=int(n); return true;
}
Result nativeInspect(const Options &o,Snapshot *s)
{
    *s=Snapshot{};
    if (!InstallManager::isGnomeDesktop(qEnvironmentVariable("XDG_CURRENT_DESKTOP")) || qEnvironmentVariable("XDG_SESSION_TYPE")!=QStringLiteral("wayland")) {
        s->reason=QStringLiteral("Automatic GNOME taskbar activation requires GNOME Wayland; this desktop is unchanged."); return {true,{}};
    }
    Options defaults; auto result=InstallManager::resolveOptions({},&defaults); if (!result.ok) return result;
    if (o.dataHome!=defaults.dataHome || o.configHome!=defaults.configHome) return fail(QStringLiteral("GNOME activation roots must match the current session's XDG directories."));
    if (!ownedBus(shellBus)) { s->reason=QStringLiteral("The current user's GNOME Shell bus service is unavailable; it was not started."); return {true,{}}; }
    const auto properties=call(shellBus,shellPath,QStringLiteral("org.freedesktop.DBus.Properties"),QStringLiteral("GetAll"),{shellInterface});
    if (properties.type()!=QDBusMessage::ReplyMessage || properties.arguments().size()!=1) return fail(QStringLiteral("Cannot inspect GNOME extension capabilities."));
    const auto fields=dictionary(properties.arguments()[0]); s->version=fields.value(QStringLiteral("ShellVersion")).toString();
    const auto version=QRegularExpression(QStringLiteral("^(4[6-9]|50)(?:\\.|$)")).match(s->version);
    if (!version.hasMatch()) { s->reason=QStringLiteral("This GNOME Shell version is outside the supported 46–50 API range."); return {true,{}}; }
    if (fields.value(QStringLiteral("UserExtensionsEnabled")).metaType()!=QMetaType::fromType<bool>()) return fail(QStringLiteral("GNOME extension policy did not provide a typed boolean."));
    s->userExtensionsEnabled=fields.value(QStringLiteral("UserExtensionsEnabled")).toBool(); s->supported=true;
    for (const auto &uuid : knownDockIds()+QStringList{InstallManager::gnomeExtensionId()}) {
        const auto reply=call(shellBus,shellPath,shellInterface,QStringLiteral("GetExtensionInfo"),{uuid});
        if (reply.type()!=QDBusMessage::ReplyMessage || reply.arguments().size()!=1) return fail(QStringLiteral("Cannot inspect a GNOME extension's state."));
        const auto info=dictionary(reply.arguments()[0]); ExtensionInfo extension; extension.found=!info.isEmpty();
        if (extension.found) {
            if (info.size()>128 || info.value(QStringLiteral("enabled")).metaType()!=QMetaType::fromType<bool>()
                || info.value(QStringLiteral("canChange")).metaType()!=QMetaType::fromType<bool>() || !number(info.value(QStringLiteral("state")),&extension.state))
                return fail(QStringLiteral("GNOME returned malformed extension state."));
            extension.enabled=info.value(QStringLiteral("enabled")).toBool(); extension.canChange=info.value(QStringLiteral("canChange")).toBool();
            number(info.value(QStringLiteral("version")),&extension.version); extension.path=info.value(QStringLiteral("path")).toString(); extension.error=info.value(QStringLiteral("error")).toString().left(4096);
        }
        s->extensions.insert(uuid,extension);
    }
    if (ownedBus(bridgeBus)) {
        const auto reply=call(bridgeBus,bridgePath,bridgeBus,QStringLiteral("GetStatus"));
        if (reply.type()!=QDBusMessage::ReplyMessage || reply.arguments().size()!=1) return fail(QStringLiteral("The owned GNOME bridge did not provide status."));
        const auto bytes=reply.arguments()[0].toString().toUtf8(); QJsonParseError error;
        const auto document=QJsonDocument::fromJson(bytes,&error);
        if (bytes.size()>65536 || error.error!=QJsonParseError::NoError || !document.isObject()) return fail(QStringLiteral("GNOME bridge status was malformed or oversized."));
        s->bridgeAvailable=true; s->bridgeStatus=document.object();
    }
    return {true,{}};
}
Runtime resolved(const Runtime &input)
{
    Runtime r=input; if (!r.inspect) r.inspect=nativeInspect;
    if (!r.setEnabled) r.setEnabled=[](const QString &uuid,bool enabled) {
        if (uuid!=InstallManager::gnomeExtensionId() && !knownDockIds().contains(uuid)) return fail(QStringLiteral("Unowned extension operation refused."));
        const auto reply=call(shellBus,shellPath,shellInterface,enabled ? QStringLiteral("EnableExtension") : QStringLiteral("DisableExtension"),{uuid});
        return reply.type()==QDBusMessage::ReplyMessage && reply.arguments().size()==1 && reply.arguments()[0].metaType()==QMetaType::fromType<bool>() && reply.arguments()[0].toBool()
            ? Result{true,{}} : fail(QStringLiteral("GNOME rejected the owned extension state change."));
    };
    if (!r.reloadTaskbar) r.reloadTaskbar=[] {
        const auto reply=call(bridgeBus,bridgePath,bridgeBus,QStringLiteral("ReloadTaskbar"));
        return reply.type()==QDBusMessage::ReplyMessage && reply.arguments().size()==1 && reply.arguments()[0].metaType()==QMetaType::fromType<bool>() && reply.arguments()[0].toBool()
            ? Result{true,{}} : fail(QStringLiteral("GNOME taskbar reload was not accepted; a new login may be required."));
    };
    if (!r.wait) r.wait=[](int milliseconds) { QThread::msleep(static_cast<unsigned long>(milliseconds)); };
    return r;
}
bool rectangle(const QJsonValue &value)
{
    if (!value.isObject()) return false; const auto object=value.toObject();
    for (const auto &key : {QStringLiteral("monitor"),QStringLiteral("x"),QStringLiteral("y"),QStringLiteral("width"),QStringLiteral("height")})
        if (!object.value(key).isDouble() || !std::isfinite(object.value(key).toDouble())) return false;
    const auto monitor=object.value(QStringLiteral("monitor")).toDouble();
    return monitor>=0 && std::floor(monitor)==monitor && object.value(QStringLiteral("width")).toDouble()>0 && object.value(QStringLiteral("height")).toDouble()>0;
}
bool bridgeReady(const Snapshot &s)
{
    const auto own=s.extensions.value(InstallManager::gnomeExtensionId());
    return own.enabled && own.state==1 && s.bridgeAvailable && s.bridgeStatus.value(QStringLiteral("enabled")).toBool();
}
bool ready(const Snapshot &s)
{
    const auto own=s.extensions.value(InstallManager::gnomeExtensionId()); const auto taskbar=s.bridgeStatus.value(QStringLiteral("taskbar")).toObject();
    if (!own.enabled || own.state!=1 || !s.bridgeAvailable || taskbar.value(QStringLiteral("apiVersion")).toInt()!=1
        || taskbar.value(QStringLiteral("state")).toString()!=QStringLiteral("active") || !taskbar.value(QStringLiteral("prefEnabled")).toBool()
        || !taskbar.value(QStringLiteral("enabled")).toBool() || taskbar.value(QStringLiteral("actorCount")).toInt()!=1
        || !taskbar.value(QStringLiteral("error")).isString() || !taskbar.value(QStringLiteral("error")).toString().isEmpty()
        || !rectangle(taskbar.value(QStringLiteral("reserved"))) || !rectangle(taskbar.value(QStringLiteral("workarea")))) return false;
    const auto docks=taskbar.value(QStringLiteral("ownedDockUUIDs")); if (!docks.isArray()) return false;
    for (const auto &uuid : knownDockIds()) { const auto info=s.extensions.value(uuid); if (info.enabled || info.state==1) return false; }
    QSet<QString> seen;
    for (const auto &entry : docks.toArray()) {
        if (!entry.isString() || !knownDockIds().contains(entry.toString()) || seen.contains(entry.toString())) return false;
        seen.insert(entry.toString());
        const auto info=s.extensions.value(entry.toString()); if (info.enabled || info.state==1) return false;
    }
    return true;
}
bool stale(const Snapshot &s,int version)
{
    const auto own=s.extensions.value(InstallManager::gnomeExtensionId());
    return !own.found || own.version<version || (s.bridgeAvailable && s.bridgeStatus.value(QStringLiteral("taskbar")).toObject().value(QStringLiteral("apiVersion")).toInt()!=1);
}
Result validOwnPath(const Options &o,const Snapshot &s)
{
    const auto own=s.extensions.value(InstallManager::gnomeExtensionId()); if (!own.found) return {true,{}};
    if (QFileInfo(own.path).canonicalFilePath()!=QFileInfo(InstallManager::gnomeExtensionPath(o.dataHome)).canonicalFilePath())
        return fail(QStringLiteral("GNOME loaded a different extension path; the foreign bridge was preserved."));
    return {true,{}};
}
Result fallbackDocks(const Options &o,const Runtime &r,Snapshot snapshot)
{
    QByteArray bytes; auto result=read(dockLedgerPath(o.configHome),&bytes,true); if (!result.ok) return result;
    if (bytes.isEmpty()) return {true,{}};
    if (bytes.size()>16384) return fail(QStringLiteral("GNOME dock ledger exceeds the actor's supported size; it was preserved."));
    QJsonParseError error; auto ledger=QJsonDocument::fromJson(bytes,&error).object(); const auto value=ledger.value(QStringLiteral("disabledDocks"));
    if (error.error!=QJsonParseError::NoError || ledger.size()!=3 || ledger.value(QStringLiteral("schemaVersion")).toInt()!=1
        || ledger.value(QStringLiteral("extensionUuid")).toString()!=InstallManager::gnomeExtensionId() || !value.isArray()) return fail(QStringLiteral("GNOME dock recovery ledger is invalid; it was preserved."));
    QStringList remaining;
    for (const auto &entry : value.toArray()) {
        if (!entry.isString() || !knownDockIds().contains(entry.toString()) || remaining.contains(entry.toString())) return fail(QStringLiteral("GNOME dock ledger contains an unowned or duplicate UUID."));
        remaining.append(entry.toString());
    }
    while (!remaining.isEmpty()) {
        const auto uuid=remaining.first(); const auto info=snapshot.extensions.value(uuid);
        if (info.found && !info.enabled) {
            result=r.setEnabled(uuid,true); if (!result.ok) return result;
            bool confirmed=false;
            for (int i=0;i<attempts;++i) {
                result=r.inspect(o,&snapshot); if (!result.ok) return result;
                const auto updated=snapshot.extensions.value(uuid);
                if (!updated.found || updated.enabled) { confirmed=true; break; }
                r.wait(100);
            }
            if (!confirmed) return fail(QStringLiteral("GNOME did not confirm an owned dock's restored enable choice; ledger retained."));
        }
        remaining.removeFirst(); QJsonArray next; for (const auto &id : remaining) next.append(id);
        ledger.insert(QStringLiteral("disabledDocks"),next); result=write(dockLedgerPath(o.configHome),QJsonDocument(ledger).toJson()); if (!result.ok) return result;
    }
    return QFile::remove(dockLedgerPath(o.configHome)) ? Result{true,{}} : fail(QStringLiteral("Cannot retire the owned GNOME dock ledger."));
}
Result restore(const Options &o,const Runtime &r,Receipt receipt)
{
    auto result=verifyRetry(o,receipt); if (!result.ok) return result;
    Snapshot snapshot; result=r.inspect(o,&snapshot); if (!result.ok) return result;
    if (!snapshot.supported) return fail(snapshot.reason);
    result=validOwnPath(o,snapshot); if (!result.ok) return result;
    if (receipt.introducedEnable && !snapshot.userExtensionsEnabled)
        return fail(QStringLiteral("GNOME user-extension policy now blocks verification of the owned enable choice; policy and recovery receipt were preserved."));
    if (receipt.bridgeOnly) {
        // Bridge ownership never claims taskbar preferences or dock choices.
        receipt.state=QStringLiteral("reverting"); result=saveReceipt(o,receipt); if (!result.ok) return result;
        if (receipt.introducedEnable && snapshot.extensions.value(InstallManager::gnomeExtensionId()).enabled) {
            result=r.setEnabled(InstallManager::gnomeExtensionId(),false); if (!result.ok) return result;
            bool disabled=false;
            for (int i=0;i<attempts;++i) {
                result=r.inspect(o,&snapshot); if (!result.ok) return result;
                const auto own=snapshot.extensions.value(InstallManager::gnomeExtensionId());
                if (!own.found || !own.enabled) { disabled=true; break; }
                r.wait(100);
            }
            if (!disabled) return fail(QStringLiteral("GNOME bridge enable choice was not restored; receipt retained."));
        }
        result=removeRetry(o,receipt); if (!result.ok) return result;
        if (!QFile::remove(receiptPath(o.prefix))) return fail(QStringLiteral("Cannot retire the GNOME bridge activation receipt."));
        return {true,QStringLiteral("Restored the owned GNOME bridge enable choice; taskbar preferences and docks were preserved.")};
    }
    Preferences current; result=preferences(o,&current); if (!result.ok) return result;
    const bool owned=current.existed && digest(current.bytes)==digest(enabledPreferences());
    if (!owned && current.enabled) return fail(QStringLiteral("The user changed the enabled GNOME taskbar preference; it and the activation receipt were preserved."));
    receipt.state=QStringLiteral("reverting"); saveReceipt(o,receipt);
    if (owned) {
        if (receipt.previous.existed) result=write(preferencesPath(o.configHome),receipt.previous.bytes);
        else if (!QFile::remove(preferencesPath(o.configHome))) result=fail(QStringLiteral("Cannot remove the owned GNOME taskbar preference."));
        if (!result.ok) return result;
    }
    result=r.inspect(o,&snapshot); if (!result.ok) return result;
    if (!snapshot.supported) return fail(snapshot.reason);
    result=validOwnPath(o,snapshot); if (!result.ok) return result;
    if (snapshot.bridgeAvailable) { result=r.reloadTaskbar(); if (!result.ok) return result; }
    if (receipt.introducedEnable && snapshot.extensions.value(InstallManager::gnomeExtensionId()).enabled) {
        result=r.setEnabled(InstallManager::gnomeExtensionId(),false); if (!result.ok) return result;
    }
    Preferences wanted; result=preferences(o,&wanted); if (!result.ok) return result;
    const bool keepPriorTaskbar=wanted.enabled && !receipt.introducedEnable;
    for (int i=0;i<attempts;++i) {
        result=r.inspect(o,&snapshot); if (!result.ok) return result;
        const auto taskbar=snapshot.bridgeStatus.value(QStringLiteral("taskbar")).toObject();
        if (keepPriorTaskbar || !snapshot.bridgeAvailable || (!taskbar.value(QStringLiteral("enabled")).toBool() && taskbar.value(QStringLiteral("ownedDockUUIDs")).toArray().isEmpty())) break;
        r.wait(100);
    }
    const auto stopped=snapshot.bridgeStatus.value(QStringLiteral("taskbar")).toObject();
    if (!keepPriorTaskbar && snapshot.bridgeAvailable && (stopped.value(QStringLiteral("enabled")).toBool() || !stopped.value(QStringLiteral("ownedDockUUIDs")).toArray().isEmpty()))
        return fail(QStringLiteral("GNOME taskbar has not stopped; recovery receipt retained."));
    if (!snapshot.bridgeAvailable) { result=fallbackDocks(o,r,snapshot); if (!result.ok) return result; }
    result=removeRetry(o,receipt); if (!result.ok) return result;
    if (!QFile::remove(receiptPath(o.prefix))) return fail(QStringLiteral("Cannot retire the GNOME activation receipt."));
    return {true,QStringLiteral("Restored owned GNOME taskbar preferences and extension enable choice; unrelated extensions and later user choices were preserved.")};
}
Result pending(const Options &o,Receipt *receipt)
{
    auto result=verifyRetry(o,*receipt); if (!result.ok) return result;
    receipt->state=QStringLiteral("pending-login"); receipt->retryHash=digest(retryEntry(o,receipt->bridgeOnly)); result=saveReceipt(o,*receipt); if (!result.ok) return result;
    result=write(retryAutostartPath(o.configHome),retryEntry(o,receipt->bridgeOnly),true); if (!result.ok) return result;
    return {true,QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("state"),QStringLiteral("pending-login")},{QStringLiteral("pendingLogin"),true},
        {QStringLiteral("message"),QStringLiteral("GNOME activation is pending logout/login so Shell can discover the new extension code. The owned retry launcher will finish automatically; GNOME Shell and applications were not restarted.")}}).toJson(QJsonDocument::Compact))};
}
Result capability(const Snapshot &s)
{
    if (!s.supported) return fail(s.reason);
    if (!s.userExtensionsEnabled) return fail(QStringLiteral("GNOME user extensions are disabled by existing policy; the global setting was preserved."));
    const auto own=s.extensions.value(InstallManager::gnomeExtensionId());
    if (own.found && !own.enabled && !own.canChange) return fail(QStringLiteral("GNOME policy does not allow enabling this extension."));
    return {true,{}};
}
Result installedVersion(const Options &o,int *version)
{
    QByteArray bytes; auto result=read(QDir(InstallManager::gnomeExtensionPath(o.dataHome)).filePath(QStringLiteral("metadata.json")),&bytes,false,false); if (!result.ok) return result;
    const auto object=QJsonDocument::fromJson(bytes).object(); *version=object.value(QStringLiteral("version")).toInt();
    return *version>=2 && object.value(QStringLiteral("uuid")).toString()==InstallManager::gnomeExtensionId() ? Result{true,{}} : fail(QStringLiteral("Current GNOME taskbar metadata is unavailable."));
}
} // namespace
QString receiptPath(const QString &prefix) { return QDir(prefix).filePath(QStringLiteral(".desktop-monitor-gnome-activation.json")); }
QString preferencesPath(const QString &configHome) { return QDir(configHome).filePath(QStringLiteral("desktop-monitor-v2/gnome-taskbar.json")); }
QString dockLedgerPath(const QString &configHome) { return QDir(configHome).filePath(QStringLiteral("desktop-monitor-v2/gnome-taskbar-docks.json")); }
QString retryAutostartPath(const QString &configHome) { return QDir(configHome).filePath(QStringLiteral("autostart/org.desktopmonitor.CyberdeckV2.GnomeActivation.desktop")); }
QStringList knownDockIds() { return {QStringLiteral("ubuntu-dock@ubuntu.com"),QStringLiteral("dash-to-dock@micxgx.gmail.com"),QStringLiteral("dash-to-panel@jderose9.github.com")}; }
Result plan(const Options &options,const Runtime &input)
{
    Options o; auto result=InstallManager::resolveOptions(options,&o); if (!result.ok) return result;
    const auto r=resolved(input); Snapshot snapshot; result=r.inspect(o,&snapshot); if (!result.ok) return result;
    const auto support=capability(snapshot);
    if (!support.ok) return {true,QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("supported"),false},{QStringLiteral("reason"),support.message}}).toJson(QJsonDocument::Compact))};
    result=InstallManager::verifyGnomeInstallation(o,nullptr); if (!result.ok) return result;
    result=validOwnPath(o,snapshot); if (!result.ok) return result;
    int version=0; result=installedVersion(o,&version); if (!result.ok) return result;
    Preferences prefs; result=preferences(o,&prefs); if (!result.ok) return result;
    return {true,QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("supported"),true},{QStringLiteral("state"),stale(snapshot,version) ? QStringLiteral("pending-login") : QStringLiteral("ready")},
        {QStringLiteral("version"),snapshot.version},{QStringLiteral("preferences"),preferencesPath(o.configHome)}}).toJson(QJsonDocument::Compact))};
}
Result status(const Options &options,const Runtime &input)
{
    Options o; auto result=InstallManager::resolveOptions(options,&o); if (!result.ok) return result;
    const auto r=resolved(input); Snapshot snapshot; result=r.inspect(o,&snapshot); if (!result.ok) return result;
    QJsonObject object{{QStringLiteral("supported"),capability(snapshot).ok},{QStringLiteral("reason"),capability(snapshot).message},{QStringLiteral("state"),QStringLiteral("inactive")},
        {QStringLiteral("receipt"),false},{QStringLiteral("taskbarReady"),ready(snapshot)}};
    if (QFileInfo::exists(receiptPath(o.prefix)) || QFileInfo(receiptPath(o.prefix)).isSymLink()) {
        Receipt receipt; result=loadReceipt(o,&receipt); if (!result.ok) return result;
        object.insert(QStringLiteral("state"),receipt.state); object.insert(QStringLiteral("receipt"),true);
    }
    return {true,QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact))};
}
static Result activateImpl(const Options &options,const Runtime &input,bool bridgeOnly)
{
    Options o; auto result=InstallManager::resolveOptions(options,&o); if (!result.ok) return result;
    const auto r=resolved(input); Snapshot snapshot; result=r.inspect(o,&snapshot); if (!result.ok) return result;
    result=capability(snapshot); if (!result.ok) return result;
    result=InstallManager::verifyGnomeInstallation(o,nullptr); if (!result.ok) return result;
    result=validOwnPath(o,snapshot); if (!result.ok) return result;
    QLockFile lock(QDir(o.prefix).filePath(QStringLiteral(".desktop-monitor-install.lock"))); lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return fail(QStringLiteral("Another v2 installation or activation operation is running."));
    Receipt receipt; bool promoted=false; const bool existing=QFileInfo::exists(receiptPath(o.prefix)) || QFileInfo(receiptPath(o.prefix)).isSymLink();
    if (existing) {
        result=loadReceipt(o,&receipt); if (!result.ok) return result;
        result=verifyRetry(o,receipt); if (!result.ok) return result;
        if (receipt.state!=QStringLiteral("applied") && receipt.state!=QStringLiteral("pending-login"))
            return fail(QStringLiteral("GNOME activation is unresolved; run revert-gnome before retrying."));
        result=installedVersion(o,&receipt.version); if (!result.ok) return result;
        if (!bridgeOnly) {
            Preferences current; result=preferences(o,&current); if (!result.ok) return result;
            if (receipt.bridgeOnly) {
                // Explicit taskbar activation promotes bridge-only ownership.
                result=removeRetry(o,receipt); if (!result.ok) return result;
                receipt.retryHash.clear(); promoted=true;
                receipt.previous=current; receipt.bridgeOnly=false; receipt.state=QStringLiteral("prepared");
                result=saveReceipt(o,receipt); if (!result.ok) return result;
                result=write(preferencesPath(o.configHome),enabledPreferences());
                if (!result.ok) { restore(o,r,receipt); return result; }
            } else if (!current.existed || digest(current.bytes)!=digest(enabledPreferences()))
                return fail(QStringLiteral("GNOME preference changed after activation; revert the owned activation before retrying."));
        }
        if (receipt.state==QStringLiteral("applied") && !stale(snapshot,receipt.version) && (bridgeOnly ? bridgeReady(snapshot) : ready(snapshot)))
            return {true,bridgeOnly ? QStringLiteral("The owned GNOME renderer bridge is available; taskbar choices were preserved.")
                                    : QStringLiteral("GNOME taskbar is already active; user preferences and extension choices were preserved.")};
        if (receipt.state!=QStringLiteral("pending-login") && !promoted && !(receipt.state==QStringLiteral("applied") && (bridgeOnly || stale(snapshot,receipt.version)))) return fail(QStringLiteral("GNOME activation is unresolved; run revert-gnome before retrying."));
    } else {
        receipt.bridgeOnly=bridgeOnly;
        result=installedVersion(o,&receipt.version); if (!result.ok) return result;
        result=preferences(o,&receipt.previous); if (!result.ok) return result;
        receipt.state=QStringLiteral("prepared"); result=verifyRetry(o,receipt); if (!result.ok) return result;
        result=saveReceipt(o,receipt); if (!result.ok) return result;
        if (!bridgeOnly) {
            result=write(preferencesPath(o.configHome),enabledPreferences()); if (!result.ok) { QFile::remove(receiptPath(o.prefix)); return result; }
        }
    }
    if (stale(snapshot,receipt.version)) return pending(o,&receipt);
    const auto own=snapshot.extensions.value(InstallManager::gnomeExtensionId());
    if (!receipt.previousEnableKnown) {
        receipt.previousEnableKnown=true; receipt.previousEnabled=own.enabled; receipt.introducedEnable=!own.enabled;
        receipt.state=QStringLiteral("prepared"); result=saveReceipt(o,receipt); if (!result.ok) return result;
    }
    const auto rollback=[&](const Result &cause) { if (bridgeOnly && existing) return fail(cause.message+QStringLiteral(" Owned activation receipt retained.")); const auto restored=restore(o,r,receipt); return fail(cause.message+(restored.ok ? QStringLiteral(" Owned changes were rolled back.") : QStringLiteral(" Recovery receipt retained. ")+restored.message)); };
    if (!own.enabled) { result=r.setEnabled(InstallManager::gnomeExtensionId(),true); if (!result.ok) return rollback(result); }
    bool reloaded=false;
    for (int i=0;i<attempts;++i) {
        result=r.inspect(o,&snapshot); if (!result.ok) return rollback(result);
        if (!bridgeOnly && snapshot.bridgeAvailable && !reloaded) {
            result=r.reloadTaskbar(); if (!result.ok) return rollback(result);
            reloaded=true; r.wait(0); continue;
        }
        if (bridgeOnly ? bridgeReady(snapshot) : ready(snapshot)) {
            receipt.state=QStringLiteral("applied"); result=saveReceipt(o,receipt); if (!result.ok) return rollback(result);
            result=removeRetry(o,receipt); if (!result.ok) return result;
            return {true,bridgeOnly ? QStringLiteral("Enabled the owned GNOME renderer bridge; taskbar preferences and docks were preserved.")
                                    : QStringLiteral("Activated the current user's native GNOME hologram taskbar. GNOME Shell, applications, global extension policy and v1 files were preserved.")};
        }
        r.wait(100);
    }
    return rollback(fail(bridgeOnly ? QStringLiteral("GNOME renderer bridge did not confirm readiness within its bounded startup checks.")
                                    : QStringLiteral("GNOME taskbar did not confirm native readiness within its bounded startup checks.")));
}
Result activate(const Options &options,const Runtime &input) { return activateImpl(options,input,false); }
Result activateBridgeOnly(const Options &options,const Runtime &input) { return activateImpl(options,input,true); }
Result revert(const Options &options,const Runtime &input)
{
    Options o; auto result=InstallManager::resolveOptions(options,&o); if (!result.ok) return result;
    const auto error=safeFile(receiptPath(o.prefix)); if (!error.isEmpty()) return fail(error);
    if (!QFileInfo::exists(receiptPath(o.prefix))) return {true,QStringLiteral("No owned GNOME taskbar activation needs reverting.")};
    const auto r=resolved(input); Snapshot snapshot; result=r.inspect(o,&snapshot); if (!result.ok) return result;
    if (!snapshot.supported) return fail(snapshot.reason);
    QLockFile lock(QDir(o.prefix).filePath(QStringLiteral(".desktop-monitor-install.lock"))); lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) return fail(QStringLiteral("Another v2 installation or activation operation is running."));
    Receipt receipt; result=loadReceipt(o,&receipt); if (!result.ok) return result;
    return restore(o,r,receipt);
}
} // namespace GnomeActivation
