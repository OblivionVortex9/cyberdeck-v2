# Native taskbar package and inverted header — Task 17

This records the package-only Task 17 implementation and evidence. Current
automatic activation, including preserving v1's installed override in place,
is described in [Task 18](PLASMA_ACTIVATION.md).

V2 includes its own Plasma desktop style, `cyberdeck-v2-hologram`, and an
optional native Add Panel layout, `org.desktopmonitor.CyberdeckV2.Panel`.
The style uses cyan rails, restrained magenta details and static hologram
texture to match the telemetry panels. The taskbar uses KDE's real launcher,
task manager, tray and clock, rather than drawing imitation application icons
in the monitoring surface.

The title and automatic welcome text now sit inside an inverted trapezoid:
the top is wider than the bottom. It shares the other panels' hologram fill,
edge rails, palette and typography, with extra inset to keep content away from
the sloping sides. Account, device and session information still comes from
the current Linux user's existing Workspace provider.

## Installation and activation

The per-user installer stages a private copy of both Plasma packages and
installs checksum-owned copies beneath the current XDG data directory:

- `plasma/desktoptheme/cyberdeck-v2-hologram/`
- `plasma/layout-templates/org.desktopmonitor.CyberdeckV2.Panel/`

It does not activate a desktop style, add a duplicate panel, change pinned
applications or rewrite desktop settings. These packages are harmless inactive
files on a GNOME installation; they do not turn GNOME into Plasma or replace
its taskbar. The existing GNOME desktop adapter remains separate.

On a standard Plasma 6 desktop, select **Cyberdeck v2 Hologram** in System
Settings' Plasma Style page. The equivalent native command is:

```bash
plasma-apply-desktoptheme cyberdeck-v2-hologram
```

This changes the Plasma desktop style, including other Plasma surfaces that
use its colors. It does not change application launchers or reserve screen
space by itself. Existing native panels can use the new style. If a panel is
needed, use Plasma's **Add Panel** menu and select **Cyberdeck v2 Panel**;
that optional action creates a native, space-reserving panel. Avoid adding a
second panel when an existing one already serves the same purpose. Native
widgets discover applications and session data for the current user; no
account names, absolute launcher paths or network interfaces are embedded.

At Task 17, Lenovo used v1's custom `Panel.qml` shell override, which disables
the standard SVG panel backgrounds. Activating a style cannot establish the
new background's appearance under that override. Task 17 therefore installs
v2's independent packages but leaves the active v1 taskbar, theme selection,
shell files and panel configuration unchanged. The new v2 header is active.
The v2 repository does not ship or install that legacy shell override.

The ownership manifest protects both prefix and XDG copies. Upgrades from the
previous installer schema retain ownership checks. Changed or foreign files
are reported instead of overwritten or deleted; uninstall removes only the
owned, unchanged files. Removing these files does not remove a user-created
native panel or restore a desktop style that the user selected separately.
Choose another installed Plasma Style before uninstalling an active style.

## Verification

The user requested **two** fresh verification passes for this task, overriding
the repository's default three-pass workflow. The final program, tests and
resources were frozen before both fresh builds. Final suite, native desktop
and installation results are recorded below.

Both fresh builds passed all **14/14 CTest suites**, each with **487 QtTest
entries** including setup/cleanup, zero failures and zero skips. The full layout
suite passed 89 entries; the installer suite passed 60. These include long
literal display names, responsive taper geometry and clipping, stable controls
across refresh, schema 1/2 migration, modified/foreign package refusal,
transaction rollback and preservation of extra user files.

| Pass | Fresh build | Full suite time | Completed native KDE check |
| --- | --- | --- | --- |
| 1 | Debug | 104.08 s | Passed on retry; two starts and 30 s refresh observation |
| 2 | Release | 71.98 s | Passed; two starts and 30 s refresh observation |

The two completed native checks verified Desktop role, work-area bounds,
immediate desktop interaction, ordinary-application focus preservation and
clean shutdown. Their successful observation windows had no Show Desktop exit,
renderer diagnostic or orphan probe; their own scripts/state were restored.
The first attempt at check 1 failed after about four seconds alongside an
ordinary Discord window becoming active. These concurrent events do not
establish cause. That attempt is retained and not counted; the unchanged build
then passed check 1 on retry. No production change or suppressed failure
detector was used for the retry.

The verified Release is installed and running on Lenovo. All 21 prefix payload
hashes and 13 per-user Plasma package hashes match their stage and ownership
manifest. Two installed self-tests passed, and KDE's package tool discovers
both installed IDs using the current user's normal XDG locations. KWin confirms
a Desktop surface, no normal taskbar window or startup focus stealing, and
frame/client/work-area equality at 1920 × 1036. The new header is active;
no Plasma style was activated and no panel was added.

V1 before/after comparisons are identical: clean repository at `cd3e944`,
72 tracked entries, 16 installed entries and four integration references.
A separate comparison preserved all 76 legacy taskbar theme, shell-override
and selected-style configuration hashes. The 157 frozen program/test/resource
files also match after installation. The UI remains C++17/QML; SVG assets and
the small native Plasma layout script are desktop-integration files.

KDE's actual package tool installed, discovered and removed both packages in
two clean, isolated XDG environments. Both runs also rendered the packaged
SVGs with native KSvg FrameSvg items: translucent, floating-prefix fallback,
solid, opaque and vertical frames, plus all five task states and margin hints.
The actual layout script passed QJSEngine checks with a mocked Panel API at
three font grid sizes, including refusal before panel creation if a native
widget is missing. A mocked API check does not prove a live panel's behavior.

An initial isolated removal check exposed a missing `KPackageStructure` field
in the style metadata. That field was added, the initial build was discarded
before any suite pass was counted, and verification restarted against the
final files. The failed preflight was retained and is not counted as a pass.

The first full-suite attempts ran under a sandbox that denied Unix `bind`
and `getpeername` operations (`EPERM`), causing the existing desktop-control
suite to fail. The same suite passed outside that restriction. Those attempts
are retained and do not count as verification passes; both fresh builds and
full suites were restarted with the required permissions, without changing
production or test code to weaken the socket checks.

The [native SVG render preview](screenshots/taskbar-native-frames.png) shows
the actual artwork in a test scene, not a live taskbar or user application
state. The new layout was not instantiated in the active Lenovo session,
which would add a panel/change the v1-controlled desktop. Physical Ubuntu/
GNOME, X11 and multiple-monitor checks remain unperformed for this task.

Evidence remains in `build/verification/task-NEwHLRi8/`, the workspace's
`work/task17-ui-check/` and
`work/show-desktop-fix/task17-native-{1,1-retry1,2}.jsonl`. Initial metadata and
sandbox attempts remain separate from the passing receipts. Build/runtime
logs stay outside Git; redacted fixture previews and the native SVG artwork
preview are included in this repository.

Native checks used Lenovo, Debian 13, Qt 6.8.2, Plasma/KWin 6.3.6 and LayerShellQt
6.3.4 on Wayland. The new taskbar's live widget behavior was not exercised in
a replacement session; only its native package lifecycle and SVG rendering
were exercised here. The mock layout checks and offscreen UI previews do not
establish physical behavior on every Linux desktop or compositor.
