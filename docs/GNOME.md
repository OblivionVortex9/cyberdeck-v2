# Native GNOME desktop and taskbar

The owned extension `cyberdeck-v2@desktopmonitor.local` supplies two native
integrations: a Mutter desktop role for the shared C++/QML renderer, and an
optional Shell `St` taskbar with matching hologram artwork. Extension metadata
version 2 supports capability-checked GNOME Wayland 46–50 paths. It preserves
v1 files, distribution Shell files, running applications and the user's
favorites. It does not install a global Shell theme or change global extension
policy.

## Automatic installation

Run the repository installer as the normal graphical-session user:

```bash
./scripts/install.sh
```

The universal taskbar adapter selects GNOME or Plasma from the current session.
On supported GNOME it verifies installed ownership, current XDG roots, the
current user's Shell service, Shell version and extension policy before
enabling the owned integration. `--no-taskbar` leaves activation unchanged and
installs files only. Unsupported desktops keep their existing taskbar.

The five portable extension files are `extension.js`, `metadata.json`,
`taskbar.js`, `stylesheet.css` and `hologram.svg`. On GNOME, the installer also
places these under the current data directory's
`gnome-shell/extensions/cyberdeck-v2@desktopmonitor.local/`, together with
generated `install.json`. That record contains only the absolute installed HUD
executable path; no account, interface, monitor name or pinned application list
is embedded.

New or changed extension code may require logout/login before GNOME discovers
or imports it. Activation then reports **pending-login**, saves an owned retry
launcher at
`$XDG_CONFIG_HOME/autostart/org.desktopmonitor.CyberdeckV2.GnomeActivation.desktop`,
and completes automatically during a later GNOME login. GNOME Shell and user
applications are not restarted. Native `ReloadExtension` is deprecated and
explicitly unsupported; it is not used as a way around that limitation.
[GNOME extension D-Bus implementation](https://github.com/GNOME/gnome-shell/blob/46.0/js/ui/shellDBus.js)

## Native taskbar and existing docks

The taskbar uses native Shell application discovery, favorites and running-app
tracking. Its monitor-derived chrome reserves work area through
`Main.layoutManager.addChrome`; the desktop renderer follows that updated work
area. The existing top bar retains its native indicators and gains only an
owned style class. Disabling the taskbar removes its own actors, reservations,
signals and style class.

To avoid duplicate taskbars, the controller can temporarily disable these known
conflicting extension UUIDs through GNOME's per-extension manager:

- `ubuntu-dock@ubuntu.com`
- `dash-to-dock@micxgx.gmail.com`
- `dash-to-panel@jderose9.github.com`

It records ownership before disabling a dock and restores only recorded choices
that remain disabled. Other extensions, including AppIndicators, are left
alone. Native enable/disable operations address individual UUIDs; v2 never
replaces the whole enabled-extension list or turns on the global
`UserExtensionsEnabled` setting. Existing policy that blocks user extensions
produces a diagnostic.
[GNOME extension-state implementation](https://github.com/GNOME/gnome-shell/blob/50.0/js/ui/extensionSystem.js)

Two small current-user configuration files use mode `0600`, regular-file and
UID checks, and a 16 KiB input limit:

```json
{"schemaVersion":1,"enabled":true}
```

This is `$XDG_CONFIG_HOME/desktop-monitor-v2/gnome-taskbar.json`; missing means
disabled. The adjacent private `gnome-taskbar-docks.json` ledger contains
`schemaVersion`, the fixed `extensionUuid`, and only known `disabledDocks`.
The controller owns that ledger. If its bridge is unavailable, the native
revert helper can recover only those known ledger entries.

## Activation, status and restoration

Use the intended installed manager, with original root overrides if needed:

```bash
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" taskbar-plan
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" activate-taskbar
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" taskbar-status
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" revert-taskbar
```

The GNOME-specific variants are `gnome-plan`, `activate-gnome`, `gnome-status`
and `revert-gnome`. Plans/status print JSON. Plan exits 0 when supported, 3 when
unsupported and 1 on an ownership or protocol error. Activation exits 0 for
confirmed readiness, 4 for accepted pending-login intent and 1 for failure.
The installer handles 4 as pending work rather than a completed taskbar.

The helper saves a private prepared/pending/applied receipt inside the install
prefix before changing preferences or introducing an extension enable. Success
requires native actor, strut/work-area and known-dock state confirmation.
Restoration conditionally restores the prior preference bytes/presence and
reverses the owned UUID enable only if v2 introduced it. A bridge that was
already enabled remains enabled; its prior taskbar preference is restored.
Later user choices are preserved, and a conflict or failed recovery retains
the receipt. Direct uninstall refuses active or unresolved receipts; the
uninstall script restores owned taskbar activation first.

## Shared C++ desktop surface

`install.json` selects a fixed installed executable. The bridge passes only
`--gnome-shell`, selects native Qt Wayland/`xdg-shell`, and obtains a private
`WAYLAND_SOCKET` from Mutter. No executable path or shell command is accepted
over D-Bus. Trusted-client ownership and application ID
`org.desktopmonitor.DesktopMonitorV2` must both match before a surface receives
the desktop role.

- GNOME 46–48: `Meta.WaylandClient.new`, `spawnv`, `owns_window`,
  `make_desktop` and `hide_from_window_list`.
- GNOME 49–50: `Meta.WaylandClient.new_subprocess`, `get_subprocess`,
  `owns_window`, `Meta.Window.set_type` and `hide_from_window_list`.

The source-checked Mutter APIs are recorded in the official
[46](https://github.com/GNOME/mutter/blob/46.0/src/meta/meta-wayland-client.h),
[47](https://github.com/GNOME/mutter/blob/47.0/src/meta/meta-wayland-client.h),
[48](https://github.com/GNOME/mutter/blob/48.0/src/meta/meta-wayland-client.h),
[49](https://github.com/GNOME/mutter/blob/49.0/src/meta/meta-wayland-client.h) and
[50](https://github.com/GNOME/mutter/blob/50.0/src/meta/meta-wayland-client.h)
headers, plus the [49+ window API](https://github.com/GNOME/mutter/blob/49.0/src/meta/window.h).
The single desktop surface follows the primary monitor's actual work area.
There is no ordinary-window fallback when the required native API is missing.

Service/interface: `org.desktopmonitor.CyberdeckV2.Gnome`.
Object: `/org/desktopmonitor/CyberdeckV2/Gnome`.

| Method | Result | Meaning |
| --- | --- | --- |
| `Start()` | Boolean | Request the fixed owned renderer; acceptance alone is not confirmed desktop classification. |
| `Stop()` | Boolean | Close only the owned desktop renderer. |
| `ReloadTaskbar()` | Boolean | Accept a reread/reconciliation of taskbar preferences; poll status for completion. |
| `GetStatus()` | JSON string | Renderer state/ownership/work area and the taskbar's separate API-versioned state. |

Taskbar status includes `apiVersion:1`, preference/actor state, actor count,
reserved rectangle, work area, owned dock UUIDs and error. A running renderer
does not by itself establish that the taskbar is ready.

## Verification boundary

Task 19 passed the user-requested two fresh full verification passes: Debug and
Release, each with 18 suites and 609 entries, with no failures or skips. Two
independent isolated native GNOME 48.7 workflows also passed, including real
app clicks, work-area fit, dock restoration, overflow and shutdown. The second
workflow tested 2× St scaling and the saved login retry after fresh discovery.
These use Debian-packaged GNOME/Mutter with software rendering, not the
co-founder's physical Ubuntu device. Other supported Shell versions, physical
Ubuntu Dock, X11 and multiple monitors still need native validation. See the
[Task 19 receipt](GNOME_TASKBAR.md) for evidence and limits.
