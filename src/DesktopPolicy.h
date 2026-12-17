#pragma once
#include <QString>

namespace DesktopPolicy {
enum class Backend { LayerShell, GnomeBridge, GnomeClient, X11Desktop, Unsupported };
struct Facts {
    bool wayland = false;
    bool x11 = false;
    bool gnome = false;
    bool layerShellAvailable = false;
    bool layerShellCompiled = false;
    bool trustedGnomeClient = false;
};
struct Selection { Backend backend = Backend::Unsupported; QString reason; };
Selection select(const Facts &facts);
QString name(Backend backend);
bool isGnomeDesktop(const QString &desktop);
bool validPrivateWaylandSocket(const QByteArray &socket);
}
