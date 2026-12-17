#include "SensorModel.h"
#include "SensorProbe.h"

#include <QLocale>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace {
QString category(const QString &driver)
{
    const QString name = driver.toLower();
    if (name == QStringLiteral("coretemp") || name == QStringLiteral("k10temp") || name == QStringLiteral("x86_pkg_temp")) return QStringLiteral("processor");
    if (name == QStringLiteral("amdgpu") || name == QStringLiteral("nouveau") || name == QStringLiteral("nvidia")) return QStringLiteral("graphics");
    if (name == QStringLiteral("nvme") || name == QStringLiteral("drivetemp")) return QStringLiteral("storage");
    if (name == QStringLiteral("acpitz")) return QStringLiteral("firmware");
    return QStringLiteral("device");
}

QString title(const RawSensorReading &r)
{
    const QString driver = r.driver.isEmpty() ? QStringLiteral("Device") : r.driver;
    const QString label = r.label.isEmpty() ? (r.kind == QStringLiteral("fan") ? QStringLiteral("Fan") : QStringLiteral("Temperature")) : r.label;
    if (r.kind == QStringLiteral("temperature")) {
        const QString type = category(driver);
        QString prefix;
        if (type == QStringLiteral("processor")) prefix = r.label.compare(QStringLiteral("Tctl"), Qt::CaseInsensitive) == 0 ? QStringLiteral("Processor cooling") : QStringLiteral("Processor");
        else if (type == QStringLiteral("graphics")) prefix = QStringLiteral("Graphics");
        else if (type == QStringLiteral("storage")) prefix = QStringLiteral("Storage");
        else if (type == QStringLiteral("firmware")) prefix = QStringLiteral("Firmware sensor");
        else if (QRegularExpression(QStringLiteral("^(iwlwifi(?:_[0-9]+)?|mt79(?:21|25|2x)_phy[0-9]+)$")).match(driver.toLower()).hasMatch()) prefix = QStringLiteral("Wi-Fi adapter");
        if (!prefix.isEmpty()) return prefix + QStringLiteral(" / ") + label + QStringLiteral(" (") + driver + QLatin1Char(')');
    }
    return driver + QStringLiteral(" / ") + label;
}

QString tone(int level)
{
    switch (level) {
    case 0: return QStringLiteral("#78e3b4");
    case 1: return QStringLiteral("#f5df7a");
    case 2: return QStringLiteral("#ffb36b");
    case 3: return QStringLiteral("#ff7f89");
    default: return QStringLiteral("#8aa4b6");
    }
}

void summaryMetadata(const RawSensorReading &r, SensorPresentation &p)
{
    p.kind = r.kind;
    const QString driver = r.driver.toLower();
    const QString label = r.label.trimmed().toLower();
    p.summaryGroup = category(driver);
    p.previewName = QStringLiteral("Device sensor");
    if (r.kind == QStringLiteral("fan")) {
        p.summaryGroup = QStringLiteral("fan");
        p.previewName = QStringLiteral("Cooling Fan");
    } else if (p.summaryGroup == QStringLiteral("processor")) {
        const auto core = QRegularExpression(QStringLiteral("^core\\s+([0-9]+)$")).match(label);
        if (core.hasMatch()) {
            p.previewName = QStringLiteral("Processor core %1").arg(core.captured(1));
            p.summaryPriority = 10;
        } else if (driver == QStringLiteral("k10temp") && label == QStringLiteral("tctl")) {
            p.previewName = QStringLiteral("Processor Temp.");
            p.summaryPriority = 1;
        } else {
            p.previewName = QStringLiteral("Processor Temp.");
            p.summaryPriority = label == QStringLiteral("tdie") || label.contains(QStringLiteral("package"))
                || driver == QStringLiteral("x86_pkg_temp") ? 0 : 2;
        }
    } else if (p.summaryGroup == QStringLiteral("graphics")) {
        if (label == QStringLiteral("junction") || label == QStringLiteral("hotspot") || label == QStringLiteral("hot spot")) {
            p.previewName = QStringLiteral("Graphics hotspot");
            p.summaryPriority = 1;
        } else if (label == QStringLiteral("mem") || label == QStringLiteral("memory")) {
            p.previewName = QStringLiteral("Graphics memory");
            p.summaryPriority = 2;
        } else p.previewName = QStringLiteral("Graphics Temp.");
    } else if (p.summaryGroup == QStringLiteral("storage")) {
        p.previewName = QStringLiteral("Storage temperature");
        p.summaryPriority = label == QStringLiteral("composite") ? 0 : 1;
    } else if (p.summaryGroup == QStringLiteral("firmware")) {
        p.previewName = QStringLiteral("Firmware temperature");
    } else if (QRegularExpression(QStringLiteral("^(iwlwifi(?:_[0-9]+)?|mt79(?:21|25|2x)_phy[0-9]+)$")).match(driver).hasMatch()) {
        p.summaryGroup = QStringLiteral("network");
        p.previewName = QStringLiteral("Wi-Fi Adapter Temp.");
    }
}
}

SensorPresentation SensorModel::present(const RawSensorReading &r)
{
    SensorPresentation p;
    summaryMetadata(r, p);
    p.displayName = title(r);
    p.valueText = tr("Unavailable");
    p.statusText = tr("Unavailable");
    p.statusTone = tone(-1);
    p.detail = r.error.isEmpty() ? tr("The sensor did not provide a usable reading.") : r.error;
    if (!r.available || !r.error.isEmpty()) return p;
    if (r.kind == QStringLiteral("fan")) {
        if (r.rawValue < 0 || r.rawValue > 1000000) return p;
        p.available = true;
        p.valueText = QLocale().toString(r.rawValue) + QStringLiteral(" RPM");
        p.statusText = r.rawValue == 0 ? tr("Stopped") : QString();
        p.detail = tr("Fan rotation speed reported by %1. Zero RPM can be intentional; no fan health diagnosis is inferred.").arg(r.driver);
        return p;
    }
    if (r.kind != QStringLiteral("temperature") || r.rawValue < -273150 || r.rawValue > 1000000) return p;
    p.available = true;
    const double value = r.rawValue / 1000.0;
    p.valueText = QLocale().toString(value, 'f', 1) + QStringLiteral("°C");
    const bool highReported = r.hasHigh && r.highMilliC > 0 && r.highMilliC <= 1000000;
    const bool criticalReported = r.hasCritical && r.criticalMilliC > 0 && r.criticalMilliC <= 1000000;
    const bool highIgnored = highReported && criticalReported && r.highMilliC >= r.criticalMilliC;
    const bool haveHigh = highReported && !highIgnored;
    const QString profile = category(r.driver);
    const bool estimated = profile == QStringLiteral("firmware") || (!haveHigh && !criticalReported);
    double warm = 0;
    double hot = 0;
    double critical = 0;
    bool canCritical = true;
    if (estimated) {
        if (profile == QStringLiteral("processor") || profile == QStringLiteral("graphics")) { warm = 70; hot = 85; critical = 95; }
        else if (profile == QStringLiteral("storage")) { warm = 55; hot = 65; critical = 75; }
        else if (profile == QStringLiteral("firmware")) { warm = 65; hot = 80; critical = 95; }
        else { warm = 60; hot = 75; critical = 90; }
        p.detail = tr("Estimated %1 guidance (*): Warm %2°C, Hot %3°C, Critical %4°C. Approximate app warnings, not manufacturer limits or a hardware diagnosis.")
            .arg(profile, QString::number(warm), QString::number(hot), QString::number(critical));
        if (profile == QStringLiteral("firmware")) {
            p.detail += tr(" Firmware trip limits are reference only; this sensor does not identify a specific component.");
            if (criticalReported) p.detail += tr(" Reported critical limit: %1°C.").arg(QString::number(r.criticalMilliC / 1000.0));
        }
    } else {
        canCritical = criticalReported;
        critical = r.criticalMilliC / 1000.0;
        hot = haveHigh ? r.highMilliC / 1000.0 : critical - 10;
        warm = haveHigh ? hot - 10 : critical - 20;
        p.detail = haveHigh
            ? tr("Reported high limit: %1°C. App early warning starts Warm 10°C below it; Hot starts at the high limit.").arg(QString::number(hot))
            : tr("Reported critical limit: %1°C. App early warnings start Warm 20°C below it and Hot 10°C below it.").arg(QString::number(critical));
        if (haveHigh && criticalReported) p.detail += tr(" Reported critical limit: %1°C.").arg(QString::number(critical));
        if (!criticalReported) p.detail += tr(" No critical limit was reported; Critical cannot be determined.");
        if (highIgnored) p.detail += tr(" An inconsistent high limit was ignored.");
    }
    const int level = canCritical && value >= critical ? 3 : value >= hot ? 2 : value >= warm ? 1 : 0;
    const QStringList states{tr("Normal"), tr("Warm"), tr("Hot"), tr("Critical")};
    p.statusText = states[level] + (estimated ? QStringLiteral("*") : QString());
    p.statusTone = tone(level);
    p.detail += tr(" Source: %1 / %2.").arg(r.driver, r.label);
    if (r.driver.toLower() == QStringLiteral("k10temp") && r.label.compare(QStringLiteral("Tctl"), Qt::CaseInsensitive) == 0) {
        p.detail += tr(" Tctl manages processor cooling and may include a platform offset.");
    }
    return p;
}

SensorModel::SensorModel(QObject *parent) : QAbstractListModel(parent) {}

int SensorModel::rowCount(const QModelIndex &parent) const { return parent.isValid() ? 0 : m_rows.size(); }

QVariant SensorModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.model() != this || index.column() != 0 || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto &r = m_rows[index.row()];
    switch (role) {
    case ItemKeyRole: return r.key;
    case DisplayNameRole: return r.presentation.displayName;
    case ValueTextRole: return r.presentation.valueText;
    case AvailableRole: return r.presentation.available;
    case DetailRole: return r.presentation.detail;
    case StatusTextRole: return r.presentation.statusText;
    case StatusToneRole: return r.presentation.statusTone;
    case KindRole: return r.presentation.kind;
    case PreviewNameRole: return r.presentation.previewName;
    case SummaryGroupRole: return r.presentation.summaryGroup;
    case SummaryPriorityRole: return r.presentation.summaryPriority;
    default: return {};
    }
}

QHash<int, QByteArray> SensorModel::roleNames() const
{
    return {{ItemKeyRole, "itemKey"}, {DisplayNameRole, "displayName"}, {ValueTextRole, "valueText"},
            {AvailableRole, "available"}, {DetailRole, "detail"}, {StatusTextRole, "statusText"}, {StatusToneRole, "statusTone"},
            {KindRole, "kind"}, {PreviewNameRole, "previewName"}, {SummaryGroupRole, "summaryGroup"}, {SummaryPriorityRole, "summaryPriority"}};
}

QString SensorModel::summary() const
{
    if (m_stopped) return tr("Sensor monitoring stopped");
    if (m_stale) return tr("Sensor readings are stale");
    if (!hasSnapshot()) return tr("Waiting for Linux sensors");
    if (!m_error.isEmpty()) return m_error;
    if (m_rows.isEmpty()) return tr("Linux exposes no temperature or fan sensors");
    const bool unavailable = std::any_of(m_rows.cbegin(), m_rows.cend(), [](const Row &r) { return !r.presentation.available; });
    QString text = unavailable ? tr("Some sensor readings unavailable") : tr("Live Linux temperature and fan sensors");
    if (m_truncated) text += tr(" · Inventory limited to %1 sensors").arg(SensorProbe::maximumReadings);
    return text;
}

QString SensorModel::lastUpdatedText() const
{
    return hasSnapshot() ? tr("Sensor check: %1").arg(QLocale().toString(m_lastCheck.toLocalTime().time(), QStringLiteral("HH:mm:ss")))
                         : tr("Waiting for first sensor check");
}

bool SensorModel::hasSnapshot() const { return m_lastCheck.isValid(); }
bool SensorModel::stale() const { return m_stale; }

void SensorModel::applySnapshot(const SensorSnapshot &snapshot)
{
    if (!snapshot.collectedAtUtc.isValid() || snapshot.sequence <= m_lastSequence) return;
    const qint64 age = snapshot.collectedAtUtc.msecsTo(QDateTime::currentDateTimeUtc());
    if (age > staleAfterMs || age < -1000) return;
    m_lastSequence = snapshot.sequence;
    m_lastCheck = snapshot.collectedAtUtc.toUTC();
    m_stale = false;
    m_stopped = false;
    m_error = snapshot.error;
    m_truncated = snapshot.truncated;
    if (!m_error.isEmpty()) { invalidate(m_error); emit stateChanged(); return; }
    QVector<RawSensorReading> readings = snapshot.readings;
    std::sort(readings.begin(), readings.end(), [](const auto &a, const auto &b) { return a.itemKey < b.itemKey; });
    QSet<QString> wanted;
    for (const auto &r : readings) {
        if (r.itemKey.isEmpty() || wanted.contains(r.itemKey) || readings.size() > SensorProbe::maximumReadings) {
            m_error = tr("Sensor inventory has invalid or duplicate identities");
            invalidate(m_error); emit stateChanged(); return;
        }
        wanted.insert(r.itemKey);
    }
    for (int i = m_rows.size() - 1; i >= 0; --i) {
        if (!wanted.contains(m_rows[i].key)) {
            beginRemoveRows({}, i, i);
            m_rows.removeAt(i);
            endRemoveRows();
        }
    }
    for (int i = 0; i < readings.size(); ++i) {
        const auto presentation = present(readings[i]);
        if (i >= m_rows.size() || m_rows[i].key != readings[i].itemKey) {
            beginInsertRows({}, i, i);
            m_rows.insert(i, {readings[i].itemKey, presentation});
            endInsertRows();
        } else {
            m_rows[i].presentation = presentation;
            emit dataChanged(index(i), index(i));
        }
    }
    emit stateChanged();
}

void SensorModel::invalidate(const QString &reason)
{
    for (int i = 0; i < m_rows.size(); ++i) {
        auto &p = m_rows[i].presentation;
        p.available = false;
        p.valueText = tr("Unavailable");
        p.statusText = tr("Unavailable");
        p.statusTone = tone(-1);
        p.detail = reason;
        emit dataChanged(index(i), index(i));
    }
}

void SensorModel::checkStale(const QDateTime &nowUtc)
{
    if (!hasSnapshot() || m_stale || m_stopped || !nowUtc.isValid()) return;
    const qint64 age = m_lastCheck.msecsTo(nowUtc);
    if (age <= staleAfterMs && age >= -1000) return;
    m_stale = true;
    invalidate(tr("No fresh sensor reading; waiting for the provider"));
    emit stateChanged();
}

void SensorModel::reset()
{
    m_lastCheck = {};
    m_lastSequence = 0;
    m_stale = false;
    m_stopped = false;
    m_error.clear();
    invalidate(tr("Waiting for first sensor check"));
    emit stateChanged();
}

void SensorModel::markStopped()
{
    m_stopped = true;
    m_stale = false;
    invalidate(tr("Sensor monitoring stopped"));
    emit stateChanged();
}
