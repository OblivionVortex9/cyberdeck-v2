#pragma once
#include <QString>
struct WaylandProbeResult { bool connected = false; bool layerShell = false; QString error; };
WaylandProbeResult probeWaylandDesktop();
void prepareLayerShellDesktop();
