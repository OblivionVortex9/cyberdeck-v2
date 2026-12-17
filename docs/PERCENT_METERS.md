# Percentage fields and 16-cell meters

Task 12 gives the compact hardware overview and View All the same percentage
formatting and v1-style meter component. This changes presentation only.
Linux data providers, per-user settings and automatic device discovery remain
in place. Version 1 is untouched.

## Numeric field

[`CyberTheme.percentText`](../qml/CyberTheme.qml) accepts only a JavaScript
number that is finite and within the inclusive range 0–100. It formats two
decimal places with a three-digit integer field and a percent sign:

| Input | Display |
| --- | --- |
| `0` | `000.00%` |
| `23.78` | `023.78%` |
| `100` | `100.00%` |
| Missing, null, boolean or numeric string | `N/A` |
| NaN, infinity, negative or above 100 | `N/A` |

The helper does not coerce strings/booleans or clamp an invalid value into a
healthy-looking percentage. Unavailable text uses the muted tone and the bar
has no filled cells. Other unavailable-state explanations remain in the data
models/details.

Both [`CompactUsageRow`](../qml/CompactUsageRow.qml) and
[`UsageMeter`](../qml/UsageMeter.qml) call this formatter. The number is the
two-decimal reading; it is not calculated from the count of filled cells.

## Cell count and geometry

[`SegmentedBar`](../qml/SegmentedBar.qml) draws 16 shallow parallelograms with
filled and hollow contours. The filled count is the nearest whole number to
`16 × value / 100`, with exact half-cell ties rounded to the even integer,
matching v1's Python `round` cell rule:

| Reading | Scaled cell count | Filled cells |
| --- | --- | --- |
| `3.125%` | `0.5` | `0` |
| `9.375%` | `1.5` | `2` |
| `15.625%` | `2.5` | `2` |
| `50%` | `8` | `8` |
| `100%` | `16` | `16` |

A small nonzero reading can therefore have no filled cell while its numeric
field still reports the reading. Fill is discrete, not a continuously
proportional strip. The stable `usageTrack` and `usageFill` items remain;
the fill clip width is `track width × filled cells / 16`.

Both overview and details use the shared component. Task 13 restores the
wider overview bars: they fill the space between the label and percentage.
View All bars are at most `260 × fontScale` logical pixels wide. Cells are
8 scaled pixels tall, with an 18-pixel track allowing stronger bounded glow.
Compact rows stack a full-width bar below their label/value when their width
is below `320 × fontScale`. Text, available width and native display scale
still affect the surrounding layout.

Canvases render the full hollow/filled patterns when geometry, scale or color
changes. A reading update changes the whole-cell clip width. Glow comes from
bounded static strokes, with no animation timer or continuously running blur.

| Usage | Foreground / numeric text | Static glow |
| --- | --- | --- |
| CPU | `#26a8ff` | `#26a8ff` |
| RAM and GPU | `#62ffae` | `#39ff88` |
| Disk | `#8a5cff` | `#8a5cff` |

These are usage accents, not temperature/connection-health status thresholds.
The existing models continue to supply health words and tones separately.

## Comparison with the v1 source

The v1 `desktop/sage-hologram-hud.py` source uses `format_percent` for the
zero-padded two-decimal field and `segbar` for 16 `▰`/`▱` glyphs. Its CSS uses
`#62ffae` foreground with `#39ff88` text shadow for RAM/GPU, blue for CPU and
violet for disk. V2 follows that visible format, palette and whole-cell rule.

V1 also converts inputs to Python floats and clamps finite out-of-range values.
V2 retains its strict unavailable-data contract: nonnumeric or out-of-range
input stays `N/A` and has no filled cells. The shared QML formatter uses its
two-decimal numeric formatting; the explicit ties-to-even rule above applies
to the whole-cell count.

The QML shapes use the filled/hollow slanted-cell style, enlarged in Task 13
at the user's request. They do
not depend on which Linux fallback font supplies those symbols. They are not
pixel-identical to GTK text rendering: glyph fallback, antialiasing, font
metrics, text-shadow rendering, display scaling and compositors can differ.
Embedded JetBrains Mono remains the font for the numeric fields and labels.

## Task 12 verification (historical)

The results below record Task 12. Task 13 enlarges the cells, strengthens glow
and corrects pane input handling; see its [current receipt](HARDWARE_POLISH.md).

All 133 program, test and resource files were hashed before verification and
matched afterward. Three fresh builds ran all 13 CTest suites, with 420 QtTest
entries per pass including setup/cleanup, zero failures and zero skips.

| Pass | Fresh build | CTest | Native KDE check |
| --- | --- | --- | --- |
| 1 | Debug | 13/13 passed; 56.08 s | Passed; 30 s of refresh observations |
| 2 | Release | 13/13 passed; 35.28 s | Passed; 30 s of refresh observations |
| 3 | Debug | 13/13 passed; 54.50 s | Passed; 30 s of refresh observations |

The 73-entry layout suite covers exact padded text, rounding to 100.00%,
invalid inputs in both meter components, the four half-cell ties, 0/100
boundaries, unchanged raw values, clipped whole-cell widths, delegate identity,
and overview/View All containment at normal and increased font sizes. Existing
provider, scroll, focus-return, installer and desktop-policy regressions pass.

The public overview and expanded Hardware captures were regenerated and
visually inspected. These are redacted, synthetic test-host captures, not live
native screenshots. The bar shape/palette comparison also used the v1 source;
it does not claim pixel-identical GTK rendering.

Each actual KDE run exercised two starts/stops, immediate desktop focus,
ordinary-application focus preservation and 30 seconds of live refreshes.
All three completed without a Show Desktop reset, renderer diagnostics or
orphan probes; their own scripts and previous desktop state were restored.

The tested Release build is installed and running on Lenovo. All eight
installed payload hashes match the staged build and ownership manifest, and
three installed self-tests passed. KWin confirms Desktop role, no normal
application/taskbar window or startup focus stealing, and frame/client/work
area equality at 1920 × 1036. The v1 before/after snapshot matches: 72 tracked
entries, 16 installed entries and four integration references; its working tree
remains clean at `cd3e944`.

Local logs are retained in `build/verification/task-1wkpbyJq/`, the workspace's
`work/task12-ui-check/`, and
`work/show-desktop-fix/task12-native-{1,2,3}.jsonl`. Generated build/runtime
logs stay out of Git. The local installation orchestration was corrected to
accept the documented stopped-status exit code before completing the update;
no production-code change was needed after the three-pass source freeze.

Tested platform: Debian 13, Qt 6.8.2, Plasma/KWin 6.3.6, LayerShellQt 6.3.4.
Physical GNOME, X11 and multiple-monitor verification remain separate.
Offscreen rendering and native role/focus checks do not replace hands-on
pointer/touchpad testing on those platforms.
