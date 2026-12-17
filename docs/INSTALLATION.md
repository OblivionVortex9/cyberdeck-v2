# Install the native Cyberdeck HUD

Cyberdeck v2 is a desktop-attached C++/Qt/QML interface behind ordinary
applications. The installed program has no application-window mode, window
frame, taskbar entry or application-menu launcher. Window harnesses used by
the tests are not installed. Discovery follows the current Linux account,
device, hardware, storage, interfaces and default gateway automatically.

The per-user installer runs without `sudo`. KDE/X11 uses an owned user service;
GNOME uses its owned Shell bridge. No system-wide service or login lingering is
enabled.
V1's project, installed theme/override files and services are preserved.
In a supported running Plasma 6 session it activates v2's taskbar automatically,
using a separate stock-fallback shell package and private copy of the current
panel layout. The existing Plasma user service briefly restarts. Use
`--no-taskbar` to retain the existing taskbar while starting the HUD. Use
`--files-only` for staged/headless installation without desktop activation or
runtime startup. GNOME Wayland 46–50 uses its owned native
Shell taskbar instead; new extension code may require logout/login, with an
owned retry launcher completing activation later. GNOME Shell and user apps
are not restarted. Unsupported desktops retain their taskbar. See
[Plasma activation](PLASMA_ACTIVATION.md) and [GNOME activation](GNOME.md).

## Requirements and native integration

The source baseline is C++17, Qt 6.4+, CMake 3.16+ and Ninja. Install the
[README dependencies](../README.md#build-dependencies). The installed HUD
uses system Qt libraries and QML modules; this is not a bundled distribution.

| Session | Selected native integration |
| --- | --- |
| KDE Plasma 6 / Wayland advertising layer-shell | Qt 6 LayerShellQt desktop layer, when compiled into the build. |
| GNOME Wayland 46–50 | The owned extension hosts the shared renderer through Mutter's trusted-client API and adds an optional native `St` taskbar. Supported activation enables it or reports pending-login. |
| X11 | Native X11 desktop-window role and current work area. |
| Unsupported or missing adapter | Explicit diagnostic, with no ordinary-window fallback. |

The KDE Wayland backend requires Qt 6 LayerShellQt and Wayland development
files, with the LayerShellQt library matching the system Qt installation.
A Qt 5 package does not supply that Qt 6 backend. The current native validation
machine uses Debian 13/KDE 6 with Qt 6.8. Completed checks are recorded in
[the documentation index](README.md#engineering-and-validation). Ubuntu 24.04+/GNOME 46+ is a target: APIs for
GNOME 46–50 are source-checked, while physical Ubuntu/GNOME checks remain
pending until recorded. See [GNOME.md](GNOME.md) for exact API branches.

Ubuntu 24.04 provides Qt 6.4 for GNOME builds, but its LayerShellQt development
package targets Qt 5. Debian 13 supplies the tested matching Qt 6 package.
CMake's `DM_LAYER_SHELL=AUTO|ON|OFF` controls discovery: `ON` requires both
Qt 6 LayerShellQt and `wayland-client.pc`; `OFF` excludes the layer-shell path.
The installer explicitly selects `ON` for KDE Wayland, `OFF` for GNOME and
`AUTO` otherwise, replacing a stale cached choice. Set the `DM_LAYER_SHELL`
environment variable to override this selection. It accepts only those three
values. See the README for the distribution-specific dependency distinction.

## Install and start

For an existing schema 1 windowed preview, complete the
[candidate migration gate](DESKTOP_TESTING.md#candidate-gate-for-a-legacy-migration)
before running the installer against its original prefix. Keep the working
preview, manifest and menu until all three native cycles pass. Pending or
failed checks do not justify removing that installation.

Run from the clone as the normal desktop user:

```bash
./scripts/install.sh
```

This builds Release binaries in `build/install`, stages them, and installs
under `~/.local/lib/desktop-monitor-v2`. Its `bin` directory holds the HUD,
four data probes and the manager; keep them together. Portable GNOME bridge
files are also installed under the prefix's `share/gnome-shell/extensions/`.
The Plasma style and optional Add Panel layout are installed as owned per-user
packages. Existing native panels are reused during activation; no duplicate
panel or fixed user-specific launcher list is created.

## Automatic startup

After a normal installation finishes, Cyberdeck starts through the desktop
session and Konsole can be closed. No separate launch command is required.
The owned autostart entry under
`$XDG_CONFIG_HOME/autostart/org.desktopmonitor.CyberdeckV2.desktop` (normally
`~/.config/autostart/`) starts the session controller on every graphical login.
It uses the installed paths and does not need a PATH change or menu launcher.

On KDE/X11, an owned per-user systemd unit supervises the long-running renderer
and restarts it after both a crash and a normal exit. On GNOME, the Shell bridge
supervises its actual trusted renderer child, with a capped retry delay.
The bridge's short startup request is not treated as the renderer process.

GNOME may need one logout/login to discover new extension code. If installation
reports pending-login, sign out and back in when convenient; the saved entries
complete startup without a terminal. This is distinct from confirmed readiness.
The native KDE Wayland path is checked separately from GNOME and X11; see the
[compatibility table](../README.md#compatibility) for platform-validation limits.

Monitoring continues while the graphical desktop session is active. It resumes
automatically at the next login after logout or shutdown. Uninstalling first
stops the owned supervisor/renderer and removes the startup files, so it cannot
restart the removed installation. Installation/update operations verify the
intended prefix before interrupting an existing instance.

Check the installed result from a terminal:

```bash
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-v2" --status
```

Look for `running: true`, the intended installed executable and a visible desktop
surface. Keep the installed `bin` directory together with its companion probes.

When installing in GNOME, the manager also writes `extension.js`,
`metadata.json`, `taskbar.js`, `stylesheet.css`, `hologram.svg` and generated `install.json` under
`$XDG_DATA_HOME/gnome-shell/extensions/cyberdeck-v2@desktopmonitor.local/`.
Data home defaults to `~/.local/share`. The installation record contains only
the absolute HUD executable path. Direct manager installation only writes
owned files. The shell installer then activates the current desktop's adapter.
GNOME activation addresses the owned UUID through native enable/disable calls;
it preserves unrelated extensions and global policy. The actor separately
records temporary changes to known conflicting docks for restoration.

If activation reports pending-login, log out and back in when convenient. The
owned retry entry finishes automatically; pending is not confirmed native
readiness. If changing from a KDE-only installation to GNOME, rerun installation
from that GNOME session to create its user integration. Copied files do not
imply physical validation on another device. See [GNOME.md](GNOME.md) for the
preference/ledger, supported APIs and precise restoration behavior.

## Control and diagnostics

Use the executable from the intended installation prefix:

| Option | Behavior |
| --- | --- |
| `--check-session` | Print backend, capability reason and available GNOME bridge diagnostics. |
| `--status` | Report current v2 HUD state; when available, this includes executable, PID, desktop-surface state, geometry and font readiness. Inspect fields as well as the exit code. |
| `--self-test` | Load desktop QML/fonts offscreen and check four companion protocols, without normal monitoring or network probes. |
| `--font-license` | Print the bundled JetBrains Mono license without a desktop surface. |
| `--version` | Print program version. |

```bash
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-v2" --status
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-v2" --self-test
```

A successful self-test prints `Installation self-test passed` and exits 0.
It does not establish native stacking, panel fit or GNOME activation. Use the
[native desktop checklist](DESKTOP_TESTING.md) for those observations.

The installed manager provides universal `taskbar-plan`, `taskbar-status`,
`activate-taskbar` and `revert-taskbar` commands. Native `plasma-*` and `gnome-*`
variants remain available. Plans/status use JSON. A plan exits 3 for unsupported
sessions; activation exits 4 when pending-login intent was saved, 0 when ready
and 1 on failure. The installer handles pending without claiming completion.

## Custom roots, updates and legacy migration

```bash
./scripts/install.sh \
  --prefix "$HOME/Applications/Cyberdeck 2" \
  --data-home "$HOME/.local/share" \
  --config-home "$HOME/.config" \
  --build-dir build/install-custom \
  --jobs 2
```

Prefix/data/config roots must be absolute, non-root paths without control
characters. Valid absolute `XDG_DATA_HOME` and `XDG_CONFIG_HOME` values are
used by default; unset, empty or invalid values fall back to the current
home's `.local/share` and `.config`. Quote shell arguments containing special
characters. Selected roots cannot themselves be symlinks; existing ancestors
are canonicalized, supporting a home reached through an ancestor symlink.
Managed file symlinks are refused.

Custom data/config roots must correspond to the graphical session's XDG
locations for that session to discover integration. `--build-dir` can be
relative or absolute. `--jobs` is positive, defaulting to `DM_BUILD_JOBS` or 2.
Missing dependency packages are not installed automatically.

For updates, rerun the installer with the original prefix/data/config roots.
The managed update verifies ownership, pauses its own renderer, replaces the
owned files and starts the updated installation. It must not stop an instance
belonging to another prefix. If an update fails, retain its diagnostic and
recovery information before retrying.

Use `--files-only` for isolated packaging or staging instead of activating the
current desktop. `--no-taskbar` only opts out of taskbar activation and still
starts normal monitoring.

The original windowed preview used schema 1 ownership with seven files and
an application-menu launcher. After the separate candidate passes all three
native cycles, close that specific old v2 preview before migration; it predates
the native control commands. The manager accepts that
strict legacy schema, verifies its contents/permissions/destinations, replaces
the shared binaries and removes only its recorded old v2 menu entry and SVG.
The current ownership schema is committed last; failed writes/removals roll
back. Earlier schemas retain their exact deployed ownership allowlists during
upgrade, including schema 4 installations that predate managed startup. The current
payload has 24 prefix files and, on GNOME, six owned extension integration files.
The thirteen per-user Plasma package files remain independent.
Modified or
unowned legacy artifacts cause refusal. Version 1 is outside this migration.

## Uninstall

Run the retained checkout's helper:

```bash
./scripts/uninstall.sh
```

Or remove the installation without keeping the source checkout:

```bash
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" uninstall
```

Uninstall verifies ownership, stops the managed renderer and waits for it to
exit, restores the owned taskbar activation, and removes the startup and payload
files. No separate stop or launch command is needed. Modified/unowned files or
an unresolved restoration produce a diagnostic rather than forced removal.

The installed manager works without the clone/build and infers its prefix
from its own `bin` location and manifest. Data/config roots still resolve from
the current environment. If those changed, pass the original roots explicitly:

```bash
"$HOME/Applications/Cyberdeck 2/bin/desktop-monitor-manage" uninstall \
  --data-home "$HOME/.local/share" \
  --config-home "$HOME/.config"
```

From a retained clone, `scripts/uninstall.sh` invokes the installed manager;
pass `--prefix` for a custom prefix and the same XDG overrides as installation.

Removal verifies the manifest and owned file contents/permissions. It removes
owned binaries, portable bridge/Plasma package files, autostart and recorded
per-user GNOME/Plasma integration. It preserves settings, unrelated files/extensions,
extension-enabled choices, system Qt packages and version 1. Normal manager
`uninstall` coordinates shutdown and restoration before removal. Only
`--files-only` omits live session operations for isolated staging. GNOME may need
a session refresh before its extension listing reflects removal.
If the optional Plasma style was selected separately, choose another installed
style before removal. User-created panels and their widget choices are retained.

A changed owned file, invalid manifest or mismatched root stops the operation.
Restore original contents/permissions or resolve the reported conflict, then
retry with the original roots. Keep the ownership manifest intact. There is
no force-removal option.

Direct `cmake --install` only stages native payload files. It does not create
per-user autostart, the GNOME installation record or the uninstall manifest;
use `scripts/install.sh` for the complete workflow.

Both normal uninstall entry points restore owned taskbar activation before
removing its manager and packages. A missing receipt is a no-op on file-only
installs. Active or unresolved receipts block low-level file removal so recovery
information remains available.
