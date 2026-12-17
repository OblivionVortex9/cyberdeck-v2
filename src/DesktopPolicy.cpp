#include "DesktopPolicy.h"
#include <fcntl.h>
#include <QStringList>
#include <sys/socket.h>

namespace DesktopPolicy {
Selection select(const Facts &facts)
{
    if (facts.trustedGnomeClient && facts.wayland)
        return {Backend::GnomeClient, QStringLiteral("Managed by the GNOME Shell desktop bridge.")};
    if (facts.wayland && facts.gnome)
        return {Backend::GnomeBridge, QStringLiteral("GNOME Wayland requires the installed Cyberdeck Shell extension.")};
    if (facts.wayland && facts.layerShellAvailable && facts.layerShellCompiled)
        return {Backend::LayerShell, QStringLiteral("Native compositor desktop layer; existing panel reservations are preserved.")};
    if (facts.wayland)
        return {Backend::Unsupported, facts.layerShellAvailable
                ? QStringLiteral("Build with Qt 6 LayerShellQt and Wayland client development files for this session.")
                : QStringLiteral("This Wayland compositor needs a supported native desktop adapter. No ordinary-window fallback is provided.")};
    if (facts.x11)
        return {Backend::X11Desktop, QStringLiteral("Native X11 desktop window role with the current desktop work area.")};
    return {Backend::Unsupported, QStringLiteral("No graphical desktop session was found.")};
}
QString name(Backend backend)
{
    switch (backend) {
    case Backend::LayerShell: return QStringLiteral("wayland-layer-shell");
    case Backend::GnomeBridge: return QStringLiteral("gnome-shell-bridge");
    case Backend::GnomeClient: return QStringLiteral("gnome-shell-client");
    case Backend::X11Desktop: return QStringLiteral("x11-desktop");
    default: return QStringLiteral("unsupported");
    }
}
bool isGnomeDesktop(const QString &desktop)
{
    return desktop.split(QLatin1Char(':'), Qt::SkipEmptyParts).contains(QStringLiteral("GNOME"), Qt::CaseInsensitive);
}
bool validPrivateWaylandSocket(const QByteArray &socket)
{
    bool ok = false;
    const int fd = socket.toInt(&ok);
    if (!ok || fd < 3 || fcntl(fd, F_GETFD) == -1) return false;
    int type = 0;
    socklen_t typeSize = sizeof(type);
    sockaddr_storage peer{};
    socklen_t peerSize = sizeof(peer);
    return getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &typeSize) == 0 && type == SOCK_STREAM
        && getpeername(fd, reinterpret_cast<sockaddr *>(&peer), &peerSize) == 0 && peer.ss_family == AF_UNIX;
}
}
