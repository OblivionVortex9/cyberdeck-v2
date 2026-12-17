# Cyberdeck v2

A native Linux desktop UI built with **C++17 and Qt Quick/QML**. Hologram
panels show live hardware, network and session information behind ordinary
application windows, with matching KDE Plasma and GNOME taskbar integrations.

**Install the current source:** clone this repository and follow the steps
below. The historical [v2.0.0-preview.1 source archive](https://github.com/OblivionVortex9/cyberdeck-v2/releases/tag/v2.0.0-preview.1)
predates managed startup. Review the compatibility table before installing.

**Source distribution:** the project owner confirmed generation of the bundled
wallpaper in their own ChatGPT account and approved its inclusion and
redistribution with Cyberdeck v2, downloads and previews. Component licenses
and the separate wallpaper notice are in [NOTICES.md](NOTICES.md).

![Synthetic Cyberdeck layout preview with example data and identity hidden](docs/screenshots/overview.png)

This preview uses synthetic readings and hidden identity/addresses. It shows
the shared layout, not a native desktop validation result.

## Features

- **Hardware:** CPU, RAM, whole-disk I/O activity, GPU usage, temperatures and fan speeds.
- **Uplink:** local connection details and automatically discovered VPN devices/peers.
- **Connection Health:** gateway and Internet latency, packet loss, outages and last success.
- **Workspace:** current user, device, local time and system uptime.
- **View All:** complete readings, storage capacity and source/status explanations,
  with scroll position preserved during refresh.
- **Native taskbars:** current-user application discovery, reserved window space
  and guarded restoration of owned settings.

User names, home directories, hardware, network interfaces and the default
gateway are discovered automatically. Unavailable readings stay unavailable.
Temperature estimates are marked. **DSK measures I/O activity; storage capacity
is in View All.** The default Internet probe target is configurable `1.1.1.1`.

## Compatibility

| Desktop/session | Requirements | Validation |
| --- | --- | --- |
| KDE Plasma 6 / Wayland | Qt 6 LayerShellQt and Wayland development files | Native Debian 13 / Plasma 6.3 checks passed |
| GNOME 46–50 / Wayland | Owned GNOME Shell extension; LayerShellQt is unnecessary | Native isolated GNOME 48.7 checks passed; other listed versions are API-checked |
| X11 | Qt desktop-window integration | Implemented; native validation pending |

The shared source requires **Qt 6.4+, CMake 3.16+, a C++17 compiler and Ninja**.
Ubuntu 24.04's GNOME/Qt 6.4 packages satisfy the source baseline. Its Qt 5
LayerShellQt package does **not** provide the KDE Qt 6 backend. Debian 13
provides the tested Qt 6 LayerShellQt package. Other combinations need their
own native checks; see [validation records](docs/README.md#engineering-and-validation).

The UI follows the primary display's work area. Multiple monitors, physical
Ubuntu hardware and fractional scaling have not been comprehensively tested.
Unsupported sessions report a diagnostic.

## Build dependencies

For Debian/Ubuntu:

```bash
sudo apt install build-essential cmake ninja-build pkg-config git \
  qt6-base-dev qt6-declarative-dev qt6-wayland \
  qml6-module-qtquick qml6-module-qtquick-window qml6-module-qtqml \
  qml6-module-qtqml-models qml6-module-qtqml-workerscript \
  qml6-module-qtquick-layouts libglib2.0-bin
```

For **KDE Plasma 6 / Wayland**, also install the matching **Qt 6** packages
where provided by the distribution:

```bash
sudo apt install liblayershellqtinterface-dev libwayland-dev
```

Optional telemetry dependencies are `iputils-ping`, Tailscale and NetworkManager.
Missing tools or inaccessible hardware produce an unavailable status.
JetBrains Mono is bundled under the [SIL OFL](docs/FONT-LICENSE.md).

## Install and start

Extract the source download or clone the repository, then run from its root as
the normal graphical-session user:

```bash
git clone https://github.com/OblivionVortex9/cyberdeck-v2.git
cd cyberdeck-v2
```

```bash
./scripts/install.sh
```

The installer builds Release binaries, installs under
`~/.local/lib/desktop-monitor-v2`, and enables per-user login startup. It selects
the current desktop automatically. No administrator access is needed for this
step. Custom roots and updates are covered in [the installation guide](docs/INSTALLATION.md).

On KDE, taskbar activation briefly restarts Plasma while preserving applications
and the existing panel layout. On GNOME, newly installed extension code may
require a logout/login; the saved retry launcher completes activation then.
Use `./scripts/install.sh --no-taskbar` to keep your existing taskbar while
still starting the HUD. `--files-only` stages an installation without activating
the desktop or starting monitoring.

Installation starts Cyberdeck automatically in a supported graphical session.
You can close Konsole when installation finishes. Startup is retained for every
later login, and the session supervisor restarts an exited renderer.
GNOME can require one logout/login to discover newly installed Shell integration;
the saved startup/retry entries finish setup then.

Cyberdeck runs while the graphical desktop session is active. Shutdown or logout
ends that session; it starts again when you sign in. Uninstalling stops the owned
instance and removes its automatic startup. See [automatic startup](docs/INSTALLATION.md#automatic-startup).

## Status, updates and removal

You can check the installed desktop from any terminal:

```bash
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-v2" --status
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-v2" --self-test
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" taskbar-status
```

For an update, rerun the installer with the original roots. It coordinates
the owned renderer and restarts the updated installation automatically.
For removal from a retained checkout:

```bash
./scripts/uninstall.sh
```

Removal verifies ownership and restores owned taskbar activation first. A
modified file or unresolved recovery receipt produces a diagnostic rather than
forced deletion. Source-independent removal, custom paths, old-preview migration
and GNOME activation details are in [INSTALLATION.md](docs/INSTALLATION.md).

## Development and verification

```bash
./scripts/verify.sh
```

This runs three independent fresh Debug/Release/Debug builds and all test suites.
The tests need local Unix sockets. Offscreen tests establish data, layout and
ownership contracts; compositor behavior needs the separate native checklist.
See [contributing](CONTRIBUTING.md), [documentation](docs/README.md),
[architecture](docs/ARCHITECTURE.md) and [changelog](CHANGELOG.md).

CMake's `DM_LAYER_SHELL=AUTO|ON|OFF` selects backend discovery. `ON` requires
the Qt 6 backend and fails if its dependencies are missing; `OFF` builds the
GNOME/X11 paths. Direct CMake builds default to `AUTO`. The installer selects
`ON` for KDE Wayland, `OFF` for GNOME and `AUTO` otherwise. The same-named
environment variable overrides that choice and is accepted by `verify.sh`.

For a local source download from a clean, committed Git checkout:

```bash
./scripts/source-archive.sh --output /absolute/path/outside-the-repo/cyberdeck-v2.tar.gz
```

The archive contains the selected commit's tracked files, with no `.git`,
build directories or private workspace logs. The tool prints its commit and
SHA-256 and refuses to overwrite an existing archive. The completed Ubuntu 24.04
and Debian 13 source-build, test and archive checks are recorded in
[the publication receipt](docs/PUBLICATION.md). These container checks do not
replace the native desktop validation limits above.

## Licenses

Original v2 code and documentation use the [Apache License 2.0](LICENSE).
The font and explicitly marked integration assets retain their separate
licenses. The wallpaper has separate owner-approved project distribution
permission; see [NOTICES.md](NOTICES.md) and the project [NOTICE](NOTICE).
