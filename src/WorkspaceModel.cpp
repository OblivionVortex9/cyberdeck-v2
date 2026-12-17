#include "WorkspaceModel.h"
#include "WorkspaceProbe.h"

#include <QLocale>

WorkspaceModel::WorkspaceModel(QObject *parent) : QObject(parent) {}

QString WorkspaceModel::summary() const
{
    if (m_stopped) return tr("Workspace monitoring stopped");
    if (m_stale) return tr("Workspace readings are stale");
    if (!hasSnapshot()) return tr("Waiting for workspace discovery");
    return userAvailable() && deviceAvailable() && uptimeAvailable()
        ? tr("Live account, device and system uptime") : tr("Some workspace readings are unavailable");
}

QString WorkspaceModel::lastUpdatedText() const
{
    return hasSnapshot()
        ? tr("Workspace check: %1").arg(QLocale().toString(m_lastCheck.toLocalTime().time(), QStringLiteral("HH:mm:ss")))
        : tr("Waiting for first workspace check");
}

bool WorkspaceModel::hasSnapshot() const { return m_lastCheck.isValid(); }
bool WorkspaceModel::stale() const { return m_stale; }
bool WorkspaceModel::userAvailable() const { return m_snapshot.userAvailable; }
QString WorkspaceModel::displayName() const { return userAvailable() ? m_snapshot.displayName : tr("Unavailable"); }
QString WorkspaceModel::username() const { return userAvailable() ? m_snapshot.username : tr("Unavailable"); }
QString WorkspaceModel::userDetail() const
{
    return !hasSnapshot() && !m_stopped ? tr("Waiting for first workspace check") : m_snapshot.userDetail;
}
bool WorkspaceModel::deviceAvailable() const { return m_snapshot.deviceAvailable; }
QString WorkspaceModel::deviceName() const { return deviceAvailable() ? m_snapshot.deviceName : tr("Unavailable"); }
QString WorkspaceModel::deviceDetail() const
{
    return !hasSnapshot() && !m_stopped ? tr("Waiting for first workspace check") : m_snapshot.deviceDetail;
}
bool WorkspaceModel::uptimeAvailable() const { return m_snapshot.uptimeAvailable; }
QString WorkspaceModel::uptimeText() const
{
    if (!uptimeAvailable()) return tr("Unavailable");
    const qint64 seconds = m_snapshot.uptimeSeconds;
    const QLocale locale;
    return tr("%1d %2h %3m %4s")
        .arg(locale.toString(seconds / 86400), locale.toString((seconds / 3600) % 24),
             locale.toString((seconds / 60) % 60), locale.toString(seconds % 60));
}
QString WorkspaceModel::uptimeDetail() const
{
    return !hasSnapshot() && !m_stopped ? tr("Waiting for first workspace check") : m_snapshot.uptimeDetail;
}

QString WorkspaceModel::localTimeText() const
{
    return m_clock.isValid() ? QLocale().toString(m_clock.time(), QStringLiteral("HH:mm:ss"))
                            : m_stopped ? tr("Unavailable") : tr("Waiting for local time");
}
QString WorkspaceModel::localDateText() const
{
    return m_clock.isValid() ? QLocale().toString(m_clock.date(), QLocale::ShortFormat)
                            : m_stopped ? tr("Unavailable") : tr("Waiting for local date");
}
QString WorkspaceModel::timeZoneText() const
{
    if (!m_clock.isValid()) return m_stopped ? tr("Unavailable") : tr("Waiting for local time zone");
    const int offset = m_clock.offsetFromUtc();
    const int absoluteMinutes = qAbs(offset / 60);
    const QString numeric = QStringLiteral("UTC%1%2:%3")
        .arg(offset < 0 ? QStringLiteral("−") : QStringLiteral("+"))
        .arg(absoluteMinutes / 60, 2, 10, QLatin1Char('0'))
        .arg(absoluteMinutes % 60, 2, 10, QLatin1Char('0'));
    const QString abbreviation = WorkspaceProbe::cleanText(m_clock.timeZoneAbbreviation(), 64);
    return abbreviation.isEmpty() ? numeric : abbreviation + QStringLiteral(" · ") + numeric;
}

void WorkspaceModel::applySnapshot(const WorkspaceSnapshot &snapshot)
{
    if (snapshot.sequence <= m_sequence || !snapshot.collectedAtUtc.isValid()) return;
    const qint64 age = snapshot.collectedAtUtc.msecsTo(QDateTime::currentDateTimeUtc());
    if (age > staleAfterMs || age < -1000) return;
    m_sequence = snapshot.sequence;
    m_lastCheck = snapshot.collectedAtUtc.toUTC();
    m_stale = m_stopped = false;
    m_snapshot = snapshot;
    m_snapshot.username = WorkspaceProbe::cleanText(snapshot.username);
    m_snapshot.displayName = WorkspaceProbe::cleanText(snapshot.displayName);
    m_snapshot.userAvailable = snapshot.userAvailable
        && !m_snapshot.username.isEmpty() && !m_snapshot.displayName.isEmpty();
    m_snapshot.userDetail = WorkspaceProbe::cleanText(snapshot.userDetail, WorkspaceProbe::detailLimit);
    if (!m_snapshot.userAvailable) {
        m_snapshot.username.clear();
        m_snapshot.displayName.clear();
        if (snapshot.userAvailable || m_snapshot.userDetail.isEmpty()) m_snapshot.userDetail = tr("Account identity unavailable");
    }
    m_snapshot.deviceName = WorkspaceProbe::cleanText(snapshot.deviceName);
    m_snapshot.deviceAvailable = snapshot.deviceAvailable && !m_snapshot.deviceName.isEmpty();
    m_snapshot.deviceDetail = WorkspaceProbe::cleanText(snapshot.deviceDetail, WorkspaceProbe::detailLimit);
    if (!m_snapshot.deviceAvailable) {
        m_snapshot.deviceName.clear();
        if (snapshot.deviceAvailable || m_snapshot.deviceDetail.isEmpty()) m_snapshot.deviceDetail = tr("Device name unavailable");
    }
    m_snapshot.uptimeAvailable = snapshot.uptimeAvailable && snapshot.uptimeSeconds >= 0;
    m_snapshot.uptimeDetail = WorkspaceProbe::cleanText(snapshot.uptimeDetail, WorkspaceProbe::detailLimit);
    if (!m_snapshot.uptimeAvailable) {
        m_snapshot.uptimeSeconds = 0;
        if (snapshot.uptimeAvailable || m_snapshot.uptimeDetail.isEmpty()) m_snapshot.uptimeDetail = tr("System uptime unavailable");
    }
    emit stateChanged();
}

void WorkspaceModel::invalidate(const QString &reason)
{
    m_snapshot.userAvailable = m_snapshot.deviceAvailable = m_snapshot.uptimeAvailable = false;
    m_snapshot.displayName.clear();
    m_snapshot.username.clear();
    m_snapshot.deviceName.clear();
    m_snapshot.uptimeSeconds = 0;
    m_snapshot.userDetail = m_snapshot.deviceDetail = m_snapshot.uptimeDetail = reason;
}

void WorkspaceModel::checkStale(const QDateTime &nowUtc)
{
    if (m_stale || m_stopped || !hasSnapshot() || !nowUtc.isValid()) return;
    const qint64 age = m_lastCheck.msecsTo(nowUtc);
    if (age <= staleAfterMs && age >= -1000) return;
    m_stale = true;
    invalidate(tr("No fresh workspace reading; waiting for the provider"));
    emit stateChanged();
}

void WorkspaceModel::updateClock(const QDateTime &now)
{
    if (m_stopped || !now.isValid()) return;
    const auto local = now.toLocalTime();
    if (m_clock == local && m_clock.offsetFromUtc() == local.offsetFromUtc()) return;
    m_clock = local;
    emit clockChanged();
}

void WorkspaceModel::reset()
{
    m_sequence = 0;
    m_lastCheck = {};
    m_stale = m_stopped = false;
    m_clock = {};
    invalidate(tr("Waiting for first workspace check"));
    emit stateChanged();
    emit clockChanged();
}

void WorkspaceModel::markStopped()
{
    m_stopped = true;
    m_stale = false;
    m_clock = {};
    invalidate(tr("Workspace monitoring stopped"));
    emit stateChanged();
    emit clockChanged();
}
