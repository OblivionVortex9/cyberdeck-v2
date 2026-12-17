# Task 19 — native GNOME hologram taskbar

Completed on 2026-12-17 using the user's requested **two** verification passes.
The shared desktop renderer and providers remain C++17/QML. GNOME's native
adapter uses GJS, St, scoped CSS and original SVG artwork.

## Result

The existing owned GNOME extension supplies a bottom taskbar matching the
hologram panels, plus a scoped tint/artwork class on the native top bar. It
discovers the current user's favorites and running applications, deduplicates
them by desktop ID, and keeps the desktop renderer out of the app list. Native
chrome reserves space so maximized applications fit above the taskbar.

Long app lists scroll horizontally with the mouse wheel or trackpad; keyboard
focus reveals an offscreen app. Overview/fullscreen hide the bottom contents.
The native clock, system indicators, application icons and menus remain native.

The installer selects GNOME or KDE automatically from the current session and
uses the user's XDG directories. Known conflicting docks are suspended through
GNOME's per-UUID API with a private recovery ledger saved before changes. Revert
restores owned choices and removes the owned chrome/style. No distribution
Shell files, whole extension lists or global extension policy are replaced.

When GNOME has not discovered newly installed code, activation records
pending-login intent and an owned retry launcher. It finishes on a later GNOME
login; the installer treats that outcome separately from confirmed readiness.
No GNOME Shell restart is attempted. The uninstall wrapper reverses owned
activation before removing files. Schema 4 has 24 private payload files and six
GNOME integration files; independently validated older allowlists support
safe migration from schemas 1–3.

## Two fresh full verification passes

The final 169 code/build/integration/test files were hashed before verification
and unchanged afterward. Each pass used its own fresh build, runtime and cache
directories under `build/verification/task-mVS2XQfv`. Qt 6.8.2/GCC 14.2 were used.

| Pass | Build | Suites | Passing entries | Failures/skips | Test time |
| --- | --- | --- | --- | --- | --- |
| 1 | Debug | 18 | 609 | 0 / 0 | 131.49 s |
| 2 | Release | 18 | 609 | 0 / 0 | 89.82 s |

The suites include 30 actor/lifecycle entries, 13 trusted-bridge entries,
29 GNOME activation entries, 69 installer/migration entries and 17 real-wrapper
dispatch entries. They cover ownership conflicts, private file validation,
stale code, pending retry argument quoting, policy guards, rollback, native
extension rebasing, overflow, early UI teardown and prior enabled-state
restoration. The other provider, layout, Plasma and UI suites also passed.

## Two independent native GNOME workflows

Actual Debian-packaged GNOME Shell 48.7, Mutter 48.7, GJS and Dash to Dock 100
ran in private headless Wayland sessions with software rendering. Bubblewrap
isolated the home/config/data directories, runtime sockets, session/system
buses, processes and network. The real host filesystem was read-only; GNOME
packages were extracted locally without installing them into Lenovo's OS.

| Workflow | Build | Virtual display | St theme scale | Checks | Bottom reservation |
| --- | --- | --- | --- | --- | --- |
| 1 | Debug | 1280×800 | 1× | 27 passed | 1280×45 at y=755 |
| 2 | Release | 1600×1000 | 2× | 30 passed | 1600×90 at y=910 |

Both exercised real native pointer clicks that launched and focused test
applications, existing-app activation, favorite/running deduplication, the
application grid, fullscreen visibility and maximized geometry. Maximized
test windows exactly matched the work areas: 1280×722 at y=33, and 1600×876 at
y=34, ending at the taskbar's upper edge.

Each workflow enabled real Dash to Dock first, confirmed its suspension and
owned ledger, then deliberately enabled it again while v2 was active. V2
reconciled the conflict with one taskbar and the same C++ child process. Revert
restored the original dock and removed the owned actors, style class,
preferences and ledger. Repeated activation/restoration and source-independent
uninstall also succeeded. A 47-favorite list stayed within the monitor,
accepted real vertical wheel input and revealed its final button on keyboard
focus. Active Shell shutdown produced no v2 disposed-actor callbacks and kept
the owned dock ledger for recovery at the next login.

Native theme-node reads confirmed both bars used the installed `hologram.svg`.
The top bar's effective background was `[3,9,18,230]`; its cyan bottom border
was `[0,245,255,138]`, with width scaling from one to two pixels. This checks
the applied style, beyond simply finding a class name in the actor tree.

The second workflow additionally installed after Shell startup, verified
pending-login/exit 4, started a fresh private Shell, and launched the saved
desktop retry through GIO. Automatic activation completed. An initial test
attempt requested revert while that asynchronous helper still held its lock;
the expected concurrent-operation guard rejected it. The uncounted harness
attempt was corrected to wait for helper completion, then rerun successfully.
No product code changed between the two final full-suite/native passes.

Unfiltered logs, payloads, private captures, result JSON and source hashes are
retained outside Git in `../../work/task19-validation` and
`../../work/task19-gnome-runtime`, relative to this checkout. Optional system services absent
from the private environment produced expected GNOME warnings; these were not
treated as evidence that v2 passed. The explicit checks above established that.

## Preservation and platform limits

V1 remains clean at `cd3e944b120753c87b4f06837db3ae48bb08a1de`. Before/after
comparisons matched all 72 tracked entries, 16 installed configuration entries,
six referencing configuration files and 75 original theme/shell files or
symlink targets. Lenovo's v1 HUD and v2 native desktop services remain active;
the existing KDE taskbar receipt remains applied with its theme and shell
selected. No host taskbar/session changes were needed for these GNOME tests.

The implementation capability-checks GNOME Wayland 46–50; this task's actual
native runtime was **48.7**, not the co-founder's physical Ubuntu machine.
Ubuntu Dock's mode-extension handling was source-checked, while the real
conflicting dock exercised here was Dash to Dock 100. Other Shell versions,
physical Ubuntu Dock, hardware/fractional scaling, X11 and multiple monitors
still require native checks. Headless 2× St scaling is not a physical display
scaling certification.

## Use on Ubuntu/GNOME

Run as the normal logged-in GNOME user after installing the documented build
dependencies:

```bash
./scripts/install.sh
```

If it reports pending-login, log out and sign in again when convenient; the
saved launcher completes activation automatically. `--no-taskbar` installs
files without changing taskbar activation. Status and guarded restoration are
documented in [GNOME.md](GNOME.md).
