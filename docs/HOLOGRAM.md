# Static hologram panel surfaces — Task 16

The four overview panels and every View All mode now share a subtle hologram
surface. Dark scan bands, fine accent lines, a soft upper sheen and darker
edges give the panels depth against the existing wallpaper. This is a static
visual treatment, not a new telemetry layer or status effect.

Uplink, Hardware and Connection Health keep their existing overview base
opacity, and View All keeps its base color/opacity. Workspace gains a lighter
translucent foundation. Local darkening comes from texture and edge falloff,
rather than a uniformly darker replacement plate. The combined surface can
therefore look deeper or darker even where its flat base settings are
unchanged. Its appearance still depends on the wallpaper and display behind it.

## Shared treatment

`qml/HologramSurface.qml` draws a clipped Canvas beneath the panel content:

- Dark scan bands are approximately three logical pixels tall at normal text
  scale, with an eight-pixel pitch and `0.13` opacity. An accent hairline
  follows each band at `0.012` opacity.
- A quiet accent wash fades down from the top; a horizontal edge vignette
  adds depth near the sides. Small registration marks stay in the margins.
- Band spacing, band height and margin marks follow text scale. The texture
  is clipped to the surface's bounded corner shape.

Uplink, Hardware and Connection Health keep their `0.48` overview base opacity.
Workspace receives the same texture with a lighter `0.26` base opacity, violet
accents and twelve logical pixels of content inset. The common View All pane
keeps its near-opaque `251 / 255` base, using the same treatment for Hardware,
Uplink, Workspace and Connection Health details. It loads only the selected
mode's existing content.

Overview texture strength is `1.0`. View All uses `0.6` to keep long source
paragraphs quieter. This factor scales the bands, sheen, vignette and margin
marks together; it does not alter the base fill, panel shape or text.

Text, controls, status colors and meters are painted above the texture.
Scan lines do not pass over the glyphs or recolor their readings. The existing
percentage formatting, disk-activity meaning, temperature explanations and
unavailable states retain their behavior. The shared surface does not change
the embedded wallpaper's source or crop bounds.

## Input, rendering and portability

The decoration is disabled for input, cannot take keyboard focus and is
ignored by accessibility. The existing panel/control semantics remain in the
content above it. View All keeps its scroll, pointer, Close/Escape and focus
return behavior.

The Canvas repaints when its geometry or visual properties change. It has no
timer, moving scan line, animation, blur shader or new package dependency.
Ordinary model updates still use the existing content and delegates.

The surface uses bundled QML and the current theme/text scale. It contains no
account, hostname, output connector, interface, private path or device default.
Native desktop roles, work-area handling and per-user discovery stay with the
existing adapters/providers. It does not modify the user's wallpaper setting,
taskbar or the independent v1 installation.

## Verification

All 144 program, test and resource files were frozen before the final three
verification passes and matched afterward, including after installation.
Each fresh build ran all 14 CTest suites: 462 QtTest entries per pass including
setup/cleanup, zero failures and zero skips.

| Pass | Fresh build | Full suites | Completed native KDE cycle |
| --- | --- | --- | --- |
| 1 | Debug | 14/14; 76.37 s | Passed; 30 s refresh observation |
| 2 | Release | 14/14; 52.07 s | Passed; 30 s refresh observation |
| 3 | Debug | 14/14; 76.48 s | Passed on retry; 30 s refresh observation |

The 83-entry layout suite adds overview reflow/refresh coverage and all four
View All modes. It verifies one shared surface per panel, original foundations,
clipped bounds, content stacking, input/focus/touch/hover exclusion and the
accessibility ignored flag. Repeated fixture updates retain surface, row,
pane, Loader, focus and scroll identities. Actual Close pointer clicks work
in every detail mode. The existing explanation-toggle pointer regression,
percentage formatting, DSK/activity versus capacity and Cooling Fan checks
also pass. A preflight test lookup was corrected to resolve the accessibility
attached property with its QML context; the final test requires a valid true
property rather than treating an unresolved lookup as a boolean.

Public overview/detail previews were regenerated and visually inspected at
wide and narrower sizes. The first detail preview prompted the final quieter
8-pixel texture and reduced detail strength. These images use synthetic,
redacted test-host data and are not native desktop screenshots.

Three completed native KDE cycles each exercised two starts/stops, immediate
desktop focus, ordinary-application focus preservation and 30 seconds of live
refresh. They had no renderer diagnostics, orphan probes or Show Desktop exits
during their successful observation windows; their own scripts and previous
state were restored.

The first attempt at the third cycle was **not a pass**: it recorded a Show
Desktop exit at about 20.8 seconds, alongside activation of an ordinary ChatGPT
window. The trace records concurrent events and does not establish their cause.
The unchanged build then completed the third cycle on retry. Both traces are
retained; the failed attempt is not counted toward the three clean cycles.
No production source was changed or failure detection disabled for the retry.

The verified Release is installed and running on Lenovo. All eight installed
payload hashes match the stage and ownership manifest; three installed
self-tests passed. KWin confirms Desktop role, no normal taskbar window or
startup focus stealing, and frame/client/work area equality at 1920 × 1036.
The v1 before/after comparison remains unchanged: 72 tracked entries,
16 installed entries and four integration references, with a clean repository
at `cd3e944`. The existing taskbar, wallpaper selection and v1 services were
not reconfigured by this task.

Logs remain in `build/verification/task-jzd0VYFW/`, the workspace's
`work/task16-ui-check/`, and
`work/show-desktop-fix/task16-native-{1,2,3,3-retry1}.jsonl`. Generated build and
runtime evidence stays out of Git. The source hash manifest was checked again
after installation.

Tested native platform: Debian 13, Qt 6.8.2, Plasma/KWin 6.3.6 and LayerShellQt
6.3.4 on Lenovo. Physical Ubuntu/GNOME, X11 and multiple-monitor checks remain
separate. Offscreen layout/pointer tests and native focus/role observations
do not replace hands-on touchpad testing or establish pixel-identical
rendering on every compositor/display.
