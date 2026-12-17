#pragma once

#include "WorkspaceSnapshot.h"

#include <QByteArray>

namespace WorkspaceProbe {
constexpr qsizetype outputLimit = 16 * 1024;
constexpr int textLimit = 256;
constexpr int detailLimit = 512;
struct AccountNames { QString username; QString displayName; };

QString cleanText(const QString &text, int maximumLength = textLimit);
AccountNames accountNames(const QString &login, const QString &gecos);
bool parseUptime(const QByteArray &contents, qint64 &seconds, QString &error);
WorkspaceSnapshot collect();
QByteArray encode(const WorkspaceSnapshot &snapshot);
bool decode(const QByteArray &payload, WorkspaceSnapshot &snapshot, QString &error);
}
