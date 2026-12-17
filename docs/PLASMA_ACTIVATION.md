# Native Plasma taskbar activation — Task 18

The v2 taskbar uses KDE's native panel renderer with the Cyberdeck hologram
desktop style. Activation preserves native launcher, task manager, tray and
clock behavior, along with the current user's panel geometry and pinned apps.
The monitoring UI and hardware providers remain C++17/QML.

Lenovo has a legacy user shell override whose `Panel.qml` points into v1.
V2 leaves that symlink, its target, the rest of the installed v1 shell package
and the v1 theme files in their original locations. It selects its own thin
`Plasma/Shell` package, `org.desktopmonitor.cyberdeckv2`, whose fallback is the
stock shell discovered on the current system. It does not copy or patch KDE's
shell source. The fallback path is discovered during activation rather than
embedded for a particular distribution or account.

The first activation copies the current shell's flushed layout into v2's own
`plasma-org.desktopmonitor.cyberdeckv2-appletsrc` configuration. The original
layout is retained. Later activation keeps v2's own layout and user changes.
Generic KDE settings select the v2 shell and style; no v1 project or installed
theme/override file is edited, moved or removed.

Activation and restoration use the current user's XDG locations, native KDE
configuration tools and the existing Plasma user service. Other desktop
environments retain their own taskbar. A separate private activation receipt
records the previous choices and owned changes for recovery.

## Install, inspect and restore

The usual `scripts/install.sh` workflow activates the taskbar automatically in
a supported, running KDE Plasma 6 session. It first installs the owned payload
and runs the read-only activation plan. Other desktops, headless sessions and
unsupported Plasma arrangements keep their current taskbar. A conflicting or
modified owned file produces an explicit error instead of an overwrite.

```bash
./scripts/install.sh                 # supported KDE session: install and activate
./scripts/install.sh --no-taskbar    # install files without taskbar activation
```

The installed manager also supports separate operations:

```bash
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" plasma-plan
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" activate-plasma
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" plasma-status
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" revert-plasma
```

For a custom prefix or XDG roots, pass the same `--prefix`, `--data-home` and
`--config-home` options used during installation. Activation requires data and
config roots to match the running session. It verifies the installed package
hashes, Plasma version, native tools, existing user service and its actual
session-bus process identity. It rejects a service that forces a different
shell through command-line arguments. It creates no substitute desktop service.

Activation briefly stops the existing Plasma service so its latest layout is
flushed, clones that layout with private `0600` permissions, selects v2 and
starts the same service again. Other applications and the separate monitoring
renderer keep running. Repeated activation preserves v2's existing layout.
No blank replacement panel or hard-coded launcher list is generated.

The private receipt is `.desktop-monitor-plasma-activation.json` in the install
prefix. It records previous key presence/values, bounded configuration backups,
generated metadata ownership and transaction phase. Errors attempt to restore
owned selections and start Plasma. An incomplete recovery retains the receipt
and manager instead of discarding recovery information. Restoration changes
only selections still owned by v2, preserving later user choices and v2 layout
edits. Modified generated metadata or malformed receipts stop restoration
before changing settings.

KDE limits rapid restarts of its shell service. A stopped service can remain
in `failed` state after that limit is reached. Recovery handles both stopped
states, restores still-owned previous selections first, and permits one
`reset-failed`/start retry for this unit only when its reported result is
exactly `start-limit-hit`. Normal target activation, other failures and failed
readiness checks never reset the limit or enter a restart loop. The policy
itself is preserved; unresolved recovery keeps its private receipt.

`scripts/uninstall.sh` restores an owned activation before removing files.
Direct manager `uninstall` refuses while an activation receipt exists; run
`revert-plasma` first. Older file-only managers remain uninstallable through
the same script. A missing activation receipt is a no-op on other desktops.
Recovery of an active or interrupted KDE activation requires its supported
KDE session; it does not start Plasma inside GNOME.

## Verification

The user requested **two** passes for this task. All 160 program, test and
resource files were frozen before the final fresh builds and matched after
installation and both final native checks.

| Pass | Fresh build | Full suites | QtTest entries | Time | Final native cycle |
| --- | --- | --- | --- | --- | --- |
| 1 | Debug | 15/15 | 520 | 108.16 s | Passed |
| 2 | Release | 15/15 | 520 | 72.22 s | Passed |

Both complete suite runs had zero failures and zero skips. The new activation
suite passed 33 entries, including rollback, strict receipt types/permissions,
private layout cloning, preservation of later user choices, interrupted
recovery and the bounded unit-specific rate-limit recovery with negative
controls for unrelated failures. The final source also passed Bash syntax
checks and read-only native planning against Lenovo before activation.

The final Release is installed and **v2's taskbar is active on Lenovo**.
All 21 installed prefix payload hashes and 13 installed style/template hashes
match the stage and ownership manifest; two installed self-tests passed.
Both final native cycles exercised restore and reactivation, verified the
original panel ID 2, all seven widget IDs/types and pinned launcher values,
and preserved all eight pre-existing normal application/HUD windows, including
the four v1 HUD windows. Geometry comparisons wait for the complete native
work-area transition, retaining the original assertions rather than sampling
an intermediate frame.

Each final cycle verified the actual running Plasma process maps Qt cache
units whose source URL is the stock system `Panel.qml`; the legacy override's
source URL is absent. This is combined with native package-fallback validation,
selected configuration, service identity and genuine Spectacle screenshots,
rather than relying on a test scene as appearance proof. The screenshots were
visually checked and remain private, outside Git.

Each cycle also repeated activation without restarting Plasma, then mapped,
maximized, restored and closed only its own temporary verification window.
Its maximized frame equaled the 1920 × 1036 work area above the existing
44-pixel taskbar. The separate installed monitoring surface still has Desktop
role, no ordinary taskbar window or startup focus stealing, and matching
frame/client/work-area bounds. Final status confirms the verified metadata,
selected v2 shell and style, active service and applied receipt. V2 is left
active. The final native cycles were spaced beyond KDE's restart cooldown.

V1's repository remains clean at `cd3e944`: all 72 tracked entries, 16 installed
configuration entries and four original integration references are unchanged.
A separate comparison preserves the contents and symlink targets of all 75
legacy theme/shell files in their original locations. The authorized changes
are the generic KDE shell/style selections plus separately owned v2 metadata,
configuration and recovery receipt. No system shell source or service policy
was patched; KDE still reports its original three-start/one-minute limit.

Earlier attempts remain in the evidence and **do not count as final passes**.
The first native observation sampled window sizes before KDE restored the
work area; the native harness now waits for coherent panel, dock and existing
window geometry. Rapid subsequent stress hit KDE's standard start limit and
exposed a recovery gap for a stopped-but-failed service. The selected shell was
restored, recovery was corrected and regression-tested, and both fresh full
suite passes were restarted against that final code. The earlier successful
builds/native attempt are not substituted for final-code verification.

Final evidence lives in `build/verification/task-SACHRUXH/`, the workspace's
private `work/task18-activation/`, and its `native-cycle-1-final/` and
`native-cycle-2-final/` subdirectories. Their recorded manager hashes match
the installed verified Release. Native fallback/source tools live under
`work/task18-shell-proof/`; build/runtime logs and live configuration backups
stay outside Git.

Native tests used Lenovo, Debian 13, Plasma/KWin 6.3.6, Qt 6.8.2 and LayerShellQt
6.3.4 on Wayland. Automatic detection/configuration uses the current user and
system; physical Ubuntu/GNOME, X11, multiple-monitor and full logout/login
checks were not performed for this task. Unsupported sessions retain their
existing taskbar; the code does not claim a matching GNOME dock.
