# Native desktop architecture

The product is a desktop-attached cyberdeck, not a normal application window.
The old windowed v2 prototype is superseded. Git history retains its earlier
checkpoints; the active source tree and installed payload contain the native UI.

## Shared C++ and QML

`AppModel` owns the reusable CPU/memory, disk activity, storage, sensor, GPU, network/health
and Workspace controllers/models. Collection stays off the UI thread, with
bounded companion processes for potentially blocking probes. Stable identities
and incremental changes preserve delegates and scrolling. Missing capability
or stale data never becomes a synthetic healthy/zero reading.

`DeckContent.qml` is an Item containing the themed, responsive desktop overview.
It owns no normal Window, titlebar, taskbar or session policy. Fonts are embedded
under OFL 1.1; artwork and layered neon rails use static Qt Quick primitives.
The per-user settings/data contracts remain independent of desktop integration.

The wide overview groups data into Uplink on the left, Hardware on the right,
a small Workspace at the top center and Connection Health at the bottom center.
It preserves a large open center. A three-column arrangement is used at 1180
logical pixels of available content width with `fontScale` at most 1.25; narrower
or larger-text content reflows into two columns at 760 pixels, then one. The
bounded overview is designed to fit a 1920 × 1036 work area at normal text scale;
smaller work areas retain vertical scrolling.

`OverviewRowsModel` is a presentation selection over an existing source model.
It forwards the original roles through persistent source indexes and reconciles
selected keys with insert/move/remove and data changes. Value updates preserve
delegates. Selection work from per-row snapshot updates is coalesced into one
queued reconciliation. The full source model is never replaced by the preview:
the DSK row reports the busiest eligible disk's I/O activity, with filesystem
capacity retained in details. GPU uses up to two available-first rows, sensors up to three
representative temperatures and two fans, and VPN up to six entries. Sensor
kind, friendly name, component group and preference come from C++ metadata,
not QML parsing of technical labels.

`DetailsPane` is part of the same desktop surface. A Loader instantiates the
chosen hardware, uplink, Workspace or check-detail content only while open.
It binds full cached models and remains loaded through ordinary refreshes;
there is no new window or collector request. Its Flickable retains `contentY`
while values update, within valid bounds if inventory size changes. Escape or
Close unloads the pane and returns focus to the opening control. The underlying
overview retains its own delegates and scroll position.

`LinuxVpnProvider` shares the NetworkMonitor worker event loop with local
inventory/ICMP handling, but owns a separate ten-second timer and bounded
two-second collection round. Asynchronous Tailscale CLI and read-only
NetworkManager D-Bus results form their own `VpnSnapshot`. `VpnModel` uses that
snapshot's observation time; a one-second interface/health publication cannot
make old peer data fresh. A round publishes only after both sources finish or
reach their deadline, and late callbacks are discarded using round identity.
Optional provider failures do not block local link/outage monitoring. See
[the network contract](NETWORK_PROVIDER.md).

## Native desktop adapters

`DesktopPolicy` selects a supported native path from the actual session,
protocol availability and build capabilities. There is no ordinary-window mode.

Build selection uses `DM_LAYER_SHELL=AUTO|ON|OFF`. Required ON refuses missing
matching Qt 6 dependencies; OFF excludes that path for GNOME/X11 builds.
The installer explicitly resolves the current desktop's choice rather than
reusing a stale CMake cache value. Source archives contain committed files only;
build/runtime dependencies and native verification evidence are not bundled.

On compatible Wayland compositors, `DesktopHost` creates a QQuickView through
Qt 6 LayerShellQt. Its scope is `desktop`, layer Bottom, four-edge anchoring and
exclusive zone zero. The compositor supplies the bounds respecting existing
panels; code does not hardcode their thickness or reserve more desktop space.
OnDemand keyboard interactivity is configured before the first show/commit.
Layer-shell state is double-buffered: the previous first-frame gate sent
keyboard mode None with the initial commits, then requested OnDemand after
`frameSwapped` without ensuring another commit. A wire trace reproduced that
sequence, allowing an occluded surface to remain in mode None. Task 10 removes
the frame gate and commits the intended input mode initially. KWin's Bottom
OnDemand policy allows interaction without automatically activating over an
existing normal application; the native regression checks both conditions.
A desktop scope also preserves Show Desktop. Activating another application
can legitimately end Show Desktop and is not itself a renderer defect.

On GNOME Wayland, default startup uses only QCoreApplication to contact a fixed
Shell bridge. The bridge owns the native private Wayland connection and launches
`--gnome-shell`; an arbitrary command cannot use that renderer entry point
without an inherited connected Unix stream socket. Mutter gives only owned,
correctly identified surfaces its desktop role and hides them from window lists.
The same C++/QML UI is used. Work areas come from GNOME's primary monitor.
The desktop bridge remains native Shell glue around the shared renderer.
The separate `taskbar.js` module supplies the GNOME-native `St` taskbar using
Shell's app/favorites/window APIs; it does not duplicate hardware collectors.
See [GNOME.md](GNOME.md) for versioned API and ownership checks.

On X11, the Qt desktop-window role uses the screen's available geometry. This
path must be validated on the actual X11 desktop before claiming support.

One HUD follows the primary display automatically. Session/backend failures
produce diagnostics and no normal window. Actual multi-monitor/scale/hotplug
coverage is recorded separately from geometry fixtures.

## Control and lifecycle

`DesktopControl` supplies per-user status/stop and single-instance ownership
through a private Unix socket and lock. Runtime directories must belong to the
current UID with private permissions. Symlink/non-socket replacement is refused;
commands and responses are bounded. Status includes renderer identity so callers
can distinguish installations. CLI control is not a global process-name kill.

A separate v2 XDG autostart entry starts the renderer at graphical login.
On GNOME the installed bridge owns its client process; repeated Start calls are
idempotent. Clean shutdown stops all collectors/probes. v1 has separate paths
and services and is never stopped/reconfigured by v2.

## Ownership and migration

The native installer records schema 4: managed binaries, portable GNOME files,
per-user autostart, optional owned GNOME extension files and independent Plasma
style/layout-template packages. Their private and XDG copies are both owned;
direct manager installation only installs files. The shell installer separately
selects the current desktop's Plasma/GNOME activation adapter unless
`--no-taskbar` is selected. Exact schemas 1, 2 and 3 readers preserve their
earlier file allowlists. Schema 4 owns 24 prefix files, six GNOME integration
files when selected, and thirteen independent Plasma package files.
Verified obsolete v2 application-menu and
SVG files are removed transactionally; failed writes/removals roll back and the
manifest is committed last. Unrelated files, settings and extensions survive.
Installed uninstall works without a source checkout. The installer never
rewrites distribution shell files.

`PlasmaActivation` is a separate C++ desktop adapter. Its read-only plan verifies
the installed hashes, running Plasma 6 identity, native tools and current-user
service. A generated metadata-only shell package falls back to the discovered
stock system package; it bypasses a legacy user override without relocating or
editing that override. Activation stops the existing Plasma service to flush
the layout, copies it once into a private v2 configuration, selects the v2 shell
and style and starts the same service. A private prepared/applied receipt
supports bounded recovery and guarded restoration. Later user choices and v2
layout edits are preserved. The direct uninstall guard retains the helper while
that receipt exists. This adapter does not alter GNOME's taskbar or add a
standalone taskbar window. See [the activation contract](PLASMA_ACTIVATION.md).

`GnomeActivation` is a separate C++ adapter using typed, bounded, current-user
Shell D-Bus queries with service auto-start disabled. It reads the running
Shell version and extension policy, verifies installed file ownership, and
addresses only the owned UUID through native enable/disable calls. A strict
private preference document requests the taskbar; the actor monitors/reloads
that file. The controller reserves native work area and temporarily suspends
only known conflicting dock UUIDs after committing its private recovery ledger.
Its teardown restores recorded choices that are still owned. If the bridge is
absent, the C++ helper can recover only known ledger entries.

A separate private activation receipt records prior preference bytes/presence
and whether the helper introduced the bridge enable. Prior-enabled bridges stay
enabled during restoration. GNOME's global extension policy and unrelated
choices are preserved. Missing discovery or imported old code produces
pending-login intent plus an owned retry autostart entry; the helper never
restarts GNOME Shell or uses its unsupported ReloadExtension operation.
The receipt guards uninstall until activation is restored. Universal manager
commands dispatch through the current desktop, retaining the Plasma-specific
transaction independently. See [GNOME.md](GNOME.md).

## Verification boundary

`tests/qml/DeckTestWindow.qml` and `DeckTestHost` exist only in a static test
resource linked to layout/smoke/capture tools. The production renderer does not
link that resource. Shared content can therefore be exercised at exact sizes
without shipping a windowed-dashboard fallback. Geometry checks wait for bounded
coherent layout settling, then enforce unchanged containment/overlap tolerances.

The verification workflow uses three fresh Debug/Release/Debug passes across
all suites, including native-policy,
real child-process IPC, migration rollback and the unchanged GNOME bridge body
under mocked platform APIs. Three actual KDE Debug/Release/Debug native cycles
passed role, focus/stacking/workarea and clean-stop checks for Task 9. That
receipt remains historical evidence rather than acceptance of the new Task 10
change. Task 10 fixes the independently demonstrated initial input-mode commit
defect and tests immediate interaction through the native KGlobalAccel action.
It does not establish that the input bug caused the historical reset. Recent
application-switch activations were user-confirmed and explain those expected
Show Desktop exits. Task 10 passed three fresh full-suite builds and three
strengthened native runs, covering initial application focus, immediate desktop
focus and mapping/refresh/shutdown with Show Desktop enabled. The tested
Release payload was installed on Lenovo. Task 11's subsequent overview redesign
has its own three clean full-suite and three native KDE passes, live VPN
metadata check and installed-payload verification in
[the current receipt](OVERVIEW_REDESIGN.md).
GNOME fixtures establish logic, not native Mutter event timing;
physical Ubuntu/GNOME, X11 and multi-monitor validation remain separate.
See the [Task 10 record](SHOW_DESKTOP.md) for observations and protocol evidence.

Task 19 passed two fresh full Debug/Release suites and two independent native
GNOME 48.7 workflows. The native workflows exercise actual Mutter, St actors,
Wayland application windows, dock rebasing/restoration and active Shell
shutdown in isolated software-rendered sessions. Actor/API mocks and native
compositor checks have distinct coverage; neither establishes physical
validation on the co-founder's Ubuntu device. See [GNOME_TASKBAR.md](GNOME_TASKBAR.md).
