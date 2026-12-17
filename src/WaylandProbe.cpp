#include "WaylandProbe.h"
#include <QDeadlineTimer>
#include <cerrno>
#include <cstring>
#if DM_HAVE_LAYER_SHELL
#include <wayland-client.h>
#include <LayerShellQt/Shell>
#include <poll.h>
#endif

void prepareLayerShellDesktop()
{
#if DM_HAVE_LAYER_SHELL
    LayerShellQt::Shell::useLayerShell();
#endif
}

WaylandProbeResult probeWaylandDesktop()
{
    WaylandProbeResult result;
#if DM_HAVE_LAYER_SHELL
    wl_display *display = wl_display_connect(nullptr);
    if (!display) { result.error = QStringLiteral("Cannot connect to the Wayland desktop."); return result; }
    result.connected = true;
    wl_registry *registry = wl_display_get_registry(display);
    const wl_registry_listener registryListener{
        [](void *data, wl_registry *, uint32_t, const char *interface, uint32_t) {
            if (std::strcmp(interface, "zwlr_layer_shell_v1") == 0)
                static_cast<WaylandProbeResult *>(data)->layerShell = true;
        },
        [](void *, wl_registry *, uint32_t) {}
    };
    wl_registry_add_listener(registry, &registryListener, &result);
    bool done = false;
    wl_callback *sync = wl_display_sync(display);
    const wl_callback_listener callbackListener{[](void *data, wl_callback *, uint32_t) { *static_cast<bool *>(data) = true; }};
    wl_callback_add_listener(sync, &callbackListener, &done);
    QDeadlineTimer deadline(1500);
    while (!done && !deadline.hasExpired()) {
        if (wl_display_dispatch_pending(display) < 0) break;
        if (done) break;
        if (wl_display_prepare_read(display) != 0) continue;
        const int flushed = wl_display_flush(display);
        if (flushed < 0 && errno != EAGAIN) { wl_display_cancel_read(display); break; }
        pollfd descriptor{wl_display_get_fd(display), short(POLLIN | (flushed < 0 ? POLLOUT : 0)), 0};
        int ready;
        do { ready = poll(&descriptor, 1, int(deadline.remainingTime())); } while (ready < 0 && errno == EINTR && !deadline.hasExpired());
        if (ready <= 0 || (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            wl_display_cancel_read(display); break;
        }
        if (descriptor.revents & POLLIN) {
            if (wl_display_read_events(display) < 0) break;
        } else wl_display_cancel_read(display);
    }
    if (!done) { result.layerShell = false; result.error = QStringLiteral("Wayland capability query did not complete within its deadline."); }
    wl_callback_destroy(sync);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
#else
    result.error = QStringLiteral("Native LayerShellQt support was not available at build time.");
#endif
    return result;
}
