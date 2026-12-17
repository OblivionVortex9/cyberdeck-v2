# Larger meters and stable detail interactions — Task 13

The native C++/QML desktop restores responsive, wider summary bars and taller
cells while retaining the `023.78%` number format, the 16-cell whole-fill rule
and original usage colors. The eight-pixel cells sit in an eighteen-pixel
scaled track; layered static strokes strengthen the glow without an animated
blur. Summary bars fill the space between their label and percentage. Narrow
rows stack, and View All bars can grow to 260 scaled pixels.

The hardware summary labels are `Processor Temp.`, `Graphics Temp.` and
`Wi-Fi Adapter Temp.`; graphics rows use `GPU-0`, `GPU-1`, etc. Core, graphics
hotspot/memory, storage and unidentified sensors retain meaningful channel
labels. Full technical names, the Tctl offset explanation, sources and all
status thresholds remain in details. The top-center visible brand is
`KHALIBUR TECHNOLOGIES`; application identifiers and per-user automatic
identity/device discovery are unchanged.

## DSK meaning at Task 13

This section records the Task 13 implementation. Task 15 changes the overview
DSK meter to whole-disk I/O activity; the capacity readings below remain in
View All. See [current disk activity behavior](DISK_ACTIVITY.md).

DSK shows used space as a percentage of the system filesystem, computed as
`100 × (total bytes − free bytes) / total bytes`. It does not measure I/O busy
time, read/write speed or CPU-style processing. View All lists used/total GiB
and space available to the current user. It also lists home storage when it
is on a distinct filesystem. System and home are shown once when confirmed
to use the same mounted volume; uncertain topology retains separate rows.
The summary is not a sum of all physical or removable drives.

## Explanation toggle

Show/Hide status explanations should only show or hide source/threshold
paragraphs. It should not dismiss View All. The former full-backdrop passive
TapHandler could observe taps inside the pane. Four MouseAreas now cover only
outside-panel regions. Clicking outside, Close or Escape still dismisses the
pane; the underlying overview is disabled until it closes, preventing
click-through to its controls.

The toggle accepts a completed left tap and takes focus. Flickable retains its
scroll gesture. The pane, loaded content and row identities remain stable.
Content-size changes only clamp a scroll position if it falls outside the new
valid bounds; an ordinary refresh does not reset a valid scroll position.

## Verification

All 133 program, test and resource files were frozen before the final three
verification passes and matched afterward. Every clean build ran all 13 CTest
suites: 423 QtTest entries per pass including setup/cleanup, zero failures and
zero skips.

| Pass | Fresh build | Full suites | Native KDE |
| --- | --- | --- | --- |
| 1 | Debug | 13/13; 56.48 s | Passed; 30 s refresh observations |
| 2 | Release | 13/13; 36.53 s | Passed; 30 s refresh observations |
| 3 | Debug | 13/13; 56.23 s | Passed; 30 s refresh observations |

The 76-entry layout suite includes actual mapped pointer clicks on the
scrolled explanation control: five show/hide transitions, a live-model update
while hidden, stable pane/loader/sensor/GPU identities, preserved valid scroll,
inside-pane blank clicks, outside dismissal, overview re-enabling and focus
return. Existing keyboard Close/Escape and refresh regressions also pass.
Other added assertions cover responsive larger tracks, narrow/larger-font
bounds, the exact friendly labels, GPU-0 and fixed visible branding. Existing
percentage padding, strict unavailable inputs and whole-cell boundary/tie
checks remain. Automatic provider and ownership-safe installer suites pass.

Public overview/detail captures were regenerated and visually inspected.
They are synthetic/redacted test-host images, not native desktop screenshots.
The static QML glow approximates the v1 style; GTK/Qt antialiasing and text
shadows are not asserted to be pixel-identical.

Each native KDE run exercised two starts/stops, immediate desktop focus,
normal-application focus preservation and 30 seconds of actual refreshes.
All three completed without Show Desktop resets, renderer diagnostics or
orphan probes; their own scripts and previous desktop state were restored.

The tested Release payload is installed and running on Lenovo. All eight
installed hashes match the staged build and ownership manifest. Three
installed self-tests passed. KWin confirms Desktop role, no normal window or
taskbar entry, no startup focus stealing, and frame/client/work area equality
at 1920 × 1036. The v1 before/after snapshot matches: 72 tracked entries,
16 installed entries and four integration references; its repository is clean
at `cd3e944`.

Logs remain in `build/verification/task-kNuxEPwx/`, the workspace's
`work/task13-ui-check/`, and
`work/show-desktop-fix/task13-native-{1,2,3}.jsonl`. Generated build/runtime
logs are not tracked in Git. The source hash manifest was checked again after
installation.

Tested native platform: Debian 13, Qt 6.8.2, Plasma/KWin 6.3.6 and LayerShellQt
6.3.4 on Lenovo. Physical GNOME, X11 and multiple-monitor checks remain
separate. Pointer regressions use real Qt pointer events in the offscreen
host; native role/focus checks do not establish hands-on touchpad behavior
on other desktops.
