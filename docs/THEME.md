# Cyberdeck appearance

The native v2 desktop uses the visual language of v1.
It uses its cyan/magenta/violet palette, compact monospace telemetry, segmented
meters, fine rails and angular dark panels. The surface draws an embedded,
unchanged copy of the v1 wallpaper behind its telemetry. The renderer leaves
the underlying wallpaper setting alone. Supported KDE taskbar activation
selects v2's Plasma style and separate stock-fallback shell package while
preserving v1's files and original panel layout. Supported GNOME Wayland
sessions use the owned Shell taskbar and scoped top-bar styling. Stopping the monitoring
renderer reveals the underlying desktop; taskbar restoration is separate.

## Palette and typography

| Role | Color |
| --- | --- |
| Dark base | `#02050b` |
| Primary cyan | `#00f5ff` |
| Magenta accents | `#ff0088` |
| RAM/GPU usage foreground | `#62ffae` |
| RAM/GPU static glow / general green accent | `#39ff88` |
| Violet section/disk accents | `#8a5cff` |
| CPU blue | `#26a8ff` |
| Main text | `#e2f2ff` |
| Secondary text | `#9bb5c8` |

Health/status colors still come from the existing models. Status words,
unavailable states, units and estimated-threshold explanations retain their
meaning; decorative accents are not additional health ratings.

JetBrains Mono Regular and Bold are loaded from embedded resources for this
desktop UI. They work when the user's system has no JetBrains fonts installed.
Body details are quieter than module titles and readings, and text wraps at
small widths or increased font scale. The fonts are unmodified upstream
v2.304 files under OFL 1.1. See [the complete provenance](FONT-LICENSE.md).
The installed renderer exposes the full embedded notice without creating a surface:

```bash
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-v2" --font-license
```

## Layout and rendering

The top-center brand reads KHALIBUR TECHNOLOGIES; application identifiers and
per-user discovery remain independent of that visible heading.
Task 17 encloses that heading and the automatic welcome text in an inverted
trapezoid, wider at the top and narrower at the bottom. Its hologram foundation,
cyan rails, magenta detail and typography match the other overview panels.
Content has a bounded inset beyond the taper, so wrapped text and the session
button stay clear of the sloping edges at narrow widths and larger text scales.

The wide overview follows v1's network/session/system hierarchy: Uplink at the
left, a consolidated Hardware summary at the right, a small Workspace at the top
center and Connection Health at the bottom center. Flat section rails, compact
labels and bounded summaries leave a large open center instead of filling the
desktop with expanded cards. Temperature/status columns and fan RPM align with
the usage readouts. Technical names and source paragraphs belong in details.

Three-column mode requires at least 1180 logical pixels of available content
width and `fontScale <= 1.25`. At 1920 × 1036 and normal text scale the overview
fits without scrolling. Narrower or larger-text layouts reuse the same objects
in two columns at 760 pixels, then one; short work areas scroll. The content
respects the work area supplied by the native desktop adapter.

View All opens a darker, readable detail pane inside the same surface. Only its
chosen full-data content is loaded; cached model updates preserve that content
and its scroll position. Close/Escape returns focus to the opener. No floating
application window or replacement dock is added.

Task 16 gives all four overview panels and the shared View All pane a static
hologram texture: fine dark scan bands, accent hairlines, a soft top wash,
edge falloff and registration marks in the margins. The treatment sits below
the content, leaving text, status and meter colors unchanged. Uplink, Hardware
and Connection Health retain their `0.48` base opacity. Task 17 brings Workspace
to the same `0.48` opacity with cyan rails, a tapered shape, twenty pixels of
vertical inset and horizontal inset beyond the taper. View All retains its near-opaque
`251 / 255` base and uses `0.6` texture strength for quieter long paragraphs;
the overview uses `1.0`. This factor changes texture/depth accents, not the
base fill. Local texture and contrast create perceived depth without a
uniform base-color darkening. The disabled, accessibility-ignored Canvas has
no animation, timer, blur shader or new dependency. See
[hologram surfaces](HOLOGRAM.md) for behavior and Task 16 verification.

The current background is `qml/images/CyberpunkNeon.png`, copied unchanged from
the v1 project asset and embedded in Qt resources. A centered
`PreserveAspectCrop` Image fills the clipped desktop surface; asynchronous
loading, caching, smoothing and mipmaps are enabled, with a dark fallback.
There is no dependency on a user's home path, v1 checkout or Plasma wallpaper
setting, and no animated background effect. The frame, rails, inset glow and
meter cells remain QML decoration. See [wallpaper provenance and behavior](WALLPAPER.md)
and the retained [image notice](../qml/images/NOTICE.txt); the font license does
not assign a license to the image. Historical procedural-background receipts
describe the earlier implementation.

The friendly fan preview reads `Cooling Fan`; technical sensor names and RPM/
status semantics remain in the existing models and full details. There are no
production synthetic readings, fake connection traces or blinking warnings.

Usage meters share a 16-cell shallow vector bar. Whole filled cells follow
v1's ties-to-even rounding; the numeric field retains the two-decimal reading,
zero-padded as `023.78%`. Invalid or unavailable input displays `N/A`, not a
measured zero. RAM/GPU cells and numbers use `#62ffae`; the bars add a bounded static
`#39ff88` glow. CPU uses `#26a8ff` and disk uses `#8a5cff`.

DSK represents the busiest eligible whole disk's current I/O busy-time
percentage. Filesystem capacity is retained in View All's Storage section;
neither activity color nor percentage is a drive-health rating. See
[disk activity and unavailable states](DISK_ACTIVITY.md).

Compact bars fill the available space between the label and percentage,
restoring the wider overview layout. Cells are 8 scaled pixels tall inside an
18-pixel track with bounded static glow. Task 15 lowers its three glow-stroke
alphas from `0.10 / 0.20 / 0.38` to `0.075 / 0.15 / 0.28`, approximately a
quarter less opacity. Geometry, colors, spacing and percentage padding are
unchanged. Compact rows stack the full-width
bar below the label/value when narrower than `320 × fontScale`; View All uses
the same component with a `260 × fontScale` maximum width. Static Canvases redraw for geometry/style changes;
reading updates change clipping by whole cells without recreating delegates or
running an animated blur. These vectors approximate v1's filled/hollow glyph
contours; they are not a pixel-identical GTK/font-fallback rendering. See
[percentage and meter behavior](PERCENT_METERS.md) for exact rules and the
historical Task 12 verification results. Larger-meter geometry, labels and pane
input behavior were established in [Task 13](HARDWARE_POLISH.md); its DSK
capacity description is historical. Current DSK behavior and Task 15
verification results are documented in [disk activity](DISK_ACTIVITY.md). The native host has
no titlebar or normal application-menu/taskbar entry. Existing panel reservations
remain the desktop's responsibility.

No username, hostname, screen name, interface or gateway belongs in the theme.
The existing providers/settings keep discovering those for the current user.

V2 also ships the separately named `cyberdeck-v2-hologram` Plasma desktop style
and `org.desktopmonitor.CyberdeckV2.Panel` optional native panel template.
Supported SVG theme elements carry the same static interference bands, sheen
and restrained cyan/magenta accents into KDE's taskbar. Native KDE widgets
provide application, tray and clock behavior, including work-area reservation.
Task 18 makes activation automatic in supported running KDE sessions, with
`--no-taskbar` for file-only installation. Its separate stock-fallback shell
preserves the v1 override in place and keeps the existing panel widgets/pins
in a private v2 layout. See
[activation and restoration](PLASMA_ACTIVATION.md) and the
[Task 17 package receipt](TASKBAR.md).

Task 19 carries the same palette and static hologram artwork into a native
GNOME `St` taskbar through scoped CSS and `hologram.svg`. Native favorites,
running applications and desktop fonts/icons come from the current session;
the Qt renderer's embedded fonts and telemetry are unchanged. The top bar
retains its native indicators. The actor owns its chrome/work-area reservation
and temporary known-dock suspension; disabling it restores those owned changes.
No global Shell theme or user application style is replaced. Activation may
wait for logout/login when extension code is not yet discoverable. See
[GNOME integration](GNOME.md) and the [Task 19 receipt](GNOME_TASKBAR.md).

Public fixture previews are labelled synthetic and redacted; their illustrative
readings are not live telemetry. Live captures and native platform receipts are
kept separate. The shared renderer's appearance does not establish physical
Ubuntu/GNOME, X11 or multi-monitor validation.
