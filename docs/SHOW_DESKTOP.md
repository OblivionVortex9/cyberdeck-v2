# Show Desktop and startup input — Task 10

KDE intentionally leaves Show Desktop when an application is opened or switched
to. The user confirmed doing that during the recent tests. A traced reset
coincided with KWin-owned internal UI and external application activation;
the exact internal UI and the earlier untraced reset cannot be identified
retrospectively. This change does not override normal KDE window switching.

The investigation found and fixed a separate, reproducible startup-input defect.
The old host committed a surface with keyboard input disabled, then sent
OnDemand after `frameSwapped`. A Wayland trace showed no subsequent surface
commit, leaving the new keyboard policy pending and desktop focus unavailable.
Moving the focus assertion 15 seconds later still failed. Keyboard policy is
[double-buffered](https://github.com/swaywm/wlr-protocols/blob/master/unstable/wlr-layer-shell-unstable-v1.xml),
and the tested [LayerShellQt setter](https://github.com/KDE/layer-shell-qt/blob/v6.3.4/src/qwaylandlayersurface.cpp#L146-L149)
sends the request without committing the surface.

The host now sets OnDemand before its first show/commit. Bottom layer, desktop
scope, existing panel reservations and automatic primary-screen selection are
retained. It makes no explicit activation request. KWin's
[Bottom-layer policy](https://github.com/KDE/kwin/blob/v6.3.6/src/layershellv1window.cpp#L307-L319)
and [mapping guard](https://github.com/KDE/kwin/blob/v6.3.6/src/workspace.cpp#L792-L799)
preserve an existing ordinary application's focus.

## Regression coverage

`monitor_kde_show_desktop` is an explicit test-only executable, not a shipped
program or default offscreen CTest. It uses the native KGlobalAccel Show Desktop
action corresponding to Meta+D. A separately classified negative control
reproduced the immediate reset caused by a short-lived direct D-Bus
`showDesktop(true)` caller disconnecting; that does not prove the cause of a
historical longer reset.

Each native acceptance run checks:

- First mapping preserves Show Desktop's initial state and the foreground
  ordinary application's focus.
- The native Show Desktop action enables the desktop; immediate v2 focus is
  confirmed by compositor PID and desktop classification.
- Live providers refresh for 15 seconds, then the owned renderer exits cleanly.
- A second renderer maps while Show Desktop remains enabled, accepts immediate
  focus, refreshes for another 15 seconds and exits cleanly.
- Every unexpected reset fails without rearming. Temporary scripts are unloaded,
  the original desktop state is restored and no companion probes remain.

The test uses the current account/session, selected renderer and compositor
work area. It contains no Lenovo username, connector, interface or gateway
default. See [the runnable procedure](DESKTOP_TESTING.md#kde-show-desktop-regression-test).

## Acceptance results

The final source passed three fresh Debug/Release/Debug builds. Every pass
ran all 11 CTest suites: 353 QtTest entries including setup/cleanup, with zero
failures or skips. Development failures and preflights were not counted.

| Pass | Build | Complete CTest suite | Native desktop test |
| --- | --- | --- | --- |
| 1 | Debug | 11/11; 55.31 seconds | Passed; 30 seconds of updates |
| 2 | Release | 11/11; 30.77 seconds | Passed; 30 seconds of updates |
| 3 | Debug | 11/11; 47.44 seconds | Passed; 30 seconds of updates |

All three native runs began with Show Desktop off and compared the active
ordinary application's PID. Each preserved that focus during startup, granted
immediate desktop focus when requested, completed both starts/stops, unloaded
its own scripts and restored the initial state. No unexpected reset, renderer
diagnostics or orphan probes occurred: six starts and 90 seconds of updates
across the final runs.

Local evidence is retained under `build/verification/task-GflFd3wb/` and the
workspace's `work/show-desktop-fix/accept-native-{1,2,3}.jsonl`. The complete
source was hashed before verification and matched afterward. Earlier failed
attempts remain separate: the immediate-focus assertion exposed the uncommitted
input policy; simply waiting longer did not fix it. The entire three-pass
sequence was restarted after the production correction.

The tested Release payload is installed and running on Lenovo. All eight
installed payload hashes matched the ownership manifest and staged build;
three installed self-tests passed. KWin confirmed the native desktop role,
no normal window/taskbar entry, no application focus stolen, and a frame/client
area matching its automatically discovered 1920 × 1036 work area. Existing
v2 per-user settings and startup integration were retained.

Version 1's before/after comparison was unchanged: 72 tracked entries,
16 installed configuration entries and four integration references, with its
working tree clean at `cd3e944`. No v1 files, processes or configuration were
targeted. No taskbar, window-switcher or desktop shortcut settings were changed.

The tested environment is Debian 13, Plasma/KWin 6.3.6, Qt 6.8.2 and
LayerShellQt 6.3.4. This focused regression is separate from physical pointer/
long-list scrolling, GNOME, X11, multi-monitor and other compositor validation.
