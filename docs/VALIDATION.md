# Task 9 native desktop validation receipt

The current compact desktop and VPN/View All validation is recorded in
[the Task 11 receipt](OVERVIEW_REDESIGN.md).

The later Show Desktop investigation and startup-input correction are recorded
in [the Task 10 receipt](SHOW_DESKTOP.md).

This receipt covers the current C++/QML desktop renderer and its native
adapters. Earlier windowed-prototype results remain in Git history; they do
not establish native desktop integration.

## Three fresh automated passes

The final source passed three independent builds through `scripts/verify.sh`.
Each pass ran all **11 CTest suites** with **353 QtTest entries**, including
setup/cleanup entries, and **zero failures or skips**.

| Pass | Fresh build | Suites | QtTest entries | CTest duration |
| --- | --- | --- | --- | --- |
| 1 | Debug | 11/11 passed | 353 passed | 52.71 s |
| 2 | Release | 11/11 passed | 353 passed | 30.98 s |
| 3 | Debug | 11/11 passed | 353 passed | 46.53 s |

Evidence: `build/verification/task-djbIGksL/summary.tsv` and each
`pass-{1,2,3}/configure.log`, `build.log` and `test.log`. These local build
artifacts are ignored by Git.

The verified environment was Debian 13 x86_64, GCC 14.2.0, Qt/QtTest 6.8.2,
CMake 3.31.6 and Ninja 1.12.1. The native KDE backend used Plasma 6.3.6 and
Qt 6 LayerShellQt 6.3.4. This is not an execution result for older Qt or
other distribution package combinations.

The suites cover:

- `ui_smoke` and `responsive_layout`: the exact shared `DeckContent.qml`,
  bundled JetBrains Mono loading, model bindings, responsive geometry,
  keyboard/scroll reachability and incremental delegate preservation.
  Geometry must converge within a bounded wait; the original containment
  tolerance remains, and a negative fixture rejects persistent clipping.
- `hardware_provider`, `storage_provider`, `sensor_provider`, `gpu_provider`,
  `network_provider` and `workspace_provider`: live data contracts and
  controlled failure/topology fixtures, without inventing unavailable values.
- `desktop_policy`: native backend selection with no ordinary-window
  fallback, valid private Wayland transport checks and real child-process
  per-user IPC, including ownership, permissions and command limits.
- `gnome_bridge`: nine QtTest entries, including setup/cleanup, exercising
  simulated GNOME API/capability and owned-client behavior. These are fixtures,
  not a running GNOME Shell session.
- `user_install`: isolated per-user installation/migration, owned autostart
  and bridge files, path escaping, modified/unrelated-file preservation,
  rollback, source-independent removal, complete embedded font-license output
  and missing/malformed/hanging companion diagnostics.

QML geometry/rendering checks use the offscreen software renderer through a
**test-only Window host**. The renderer does not link that host resource;
resource-boundary inspection confirmed this. The installed `--self-test`
loads the shared Item and checks its four companion protocols without
starting normal providers, network checks or a desktop surface. Real IPC
checks require Unix socket binding and peer inspection to be permitted;
restricted-sandbox failures are not counted as passing runs.

## Native KDE Wayland core cycles

Three separate Debug/Release/Debug renderer cycles passed in the real KDE
Wayland session. These were native desktop-surface checks, separate from
the offscreen harness.

| Cycle | Build | Result |
| --- | --- | --- |
| 1 | Debug | Core native checks passed |
| 2 | Release | Core native checks passed |
| 3 | Debug | Core native checks passed in the monitored repeat |

Compositor inspection confirmed the desktop role, no ordinary-window role,
no titlebar or normal task/pager entry, presence across desktops, ordinary
applications above the HUD and no focus stealing. The surface matched the
existing primary-display work area, measured at 1920 × 1036. Each cycle
included an 18-second refresh observation, status/stop checks, a clean exit,
no orphan companion probes and no console output. Show Desktop remained
preserved in the successful cycles.

An earlier attempt observed an intermittent Show Desktop reset. Its cause
remains unattributed. The monitored third-cycle repeat did not reproduce it;
its D-Bus trace contained only the expected helper activation/restoration.
No product change was justified by that observation. Keep it in view during
further native testing rather than treating its cause as resolved.

Local evidence: `work/native-desktop-check/native-result-{1,2,3}.json` and
associated cycle/trace logs. These are local workspace records, not shipped
artifacts.

## Installed migration and version 1 preservation

The actual per-user installation migrated successfully from schema 1 to
schema 2. All eight payload hashes were verified; the old owned application-menu
entry and SVG were removed. The new per-user autostart entry was checked for
`NoDisplay=true` and its `--session` command. The installed `--self-test` then
passed three separate invocations.

The installed HUD is running from a transient user unit; no persistent systemd
unit file was installed. KWin reports a desktop surface, not an ordinary
window, with taskbar/pager exclusion and no active-window focus. Its frame,
client area and work area match at 1920 × 1036 on the tested 1920 × 1080 output.

The version 1 before/after comparison was unchanged: 72 tracked files,
16 installed entries and four integration references matched, with a clean
working tree at `cd3e944`. This migration did not replace version 1.

## Preview and platform limits

The external Spectacle `CaptureScreen` request timed out, so no native desktop
screenshot is claimed. Images in `docs/screenshots/` were produced by the
shared-content **test harness**, with identity redacted. Their live capture
used local hardware/Workspace data with network monitoring inactive. They
illustrate content and layout, not compositor role, stacking or panel behavior.

Physical Ubuntu/GNOME validation remains **pending** until the co-founder can
use that device. Passing GNOME fixtures does not verify extension activation,
Mutter desktop ownership, stacking, focus or work areas on that machine.
X11, other compositors, multiple-monitor arrangements/hotplug and additional
native scaling/panel configurations have not been tested. The core KDE cycles
also do not replace the full pointer, long-list scrolling and 30-second
interactive-refresh checklist in [DESKTOP_TESTING.md](DESKTOP_TESTING.md).
