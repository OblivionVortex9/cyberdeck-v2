#pragma once

#include <QDateTime>
#include <QMetaType>
#include <QString>

struct WorkspaceSnapshot
{
    quint64 sequence = 0;
    QDateTime collectedAtUtc;
    bool userAvailable = false;
    QString displayName;
    QString username;
    QString userDetail;
    bool deviceAvailable = false;
    QString deviceName;
    QString deviceDetail;
    bool uptimeAvailable = false;
    qint64 uptimeSeconds = 0;
    QString uptimeDetail;
};

Q_DECLARE_METATYPE(WorkspaceSnapshot)
