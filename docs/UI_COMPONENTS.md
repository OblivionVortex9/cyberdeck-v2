# Desktop presentation contracts

The desktop shows four summary areas backed by the complete live C++ models.
Production has no sample mode. Test-only synthetic fixtures are labelled as
such in public previews and do not establish native desktop integration.

## Overview layout

`DeckContent.qml` is a shared Item with one bounded vertical Flickable. The
native host supplies its work-area dimensions. Exact-size verification uses a
separate Window resource, not linked into or installed with the renderer.

After outer margins, available content width at least 1180 logical pixels and
`fontScale <= 1.25` selects the wide arrangement:

- Uplink is at the left, Hardware at the right.
- Workspace is small and centered at the top.
- Connection Health sits at the bottom center, leaving open space between it
  and Workspace.

At 1920 × 1036 and normal text scale the bounded overview fits without vertical
scrolling. At smaller widths or larger text, the same objects reflow into two
columns at 760 pixels of available width, then one below that. Short work areas
scroll to keep all controls accessible. Arrow keys, Page Up/Down and Home/End
scroll the focused overview. `fontScale` is a sizing/test input, not a completed
user settings interface.

## Bounded summaries and full data

| Area | Desktop summary | Detail content |
| --- | --- | --- |
| Uplink | Current device, primary default-interface address, up to six VPN entries | Full VPN connections/peers, provider diagnostics and raw local interfaces |
| Hardware | Local clock/date, CPU/RAM, one disk I/O row, up to two GPUs, three temperatures and two fans | Complete hardware, disk activity, filesystem capacity, GPU and sensor models, sources and status guidance |
| Workspace | Account greeting, device and uptime | Full account/device/session/clock information |
| Connection Health | Local and Internet target, latency, five-minute loss, one-hour outages and last success | Existing check states, explanations, capabilities and timing |

`OverviewRowsModel` forwards original source roles through persistent source
indexes. Selected rows reconcile incrementally; the source model remains intact.
Disk activity supplies the busiest eligible whole-disk summary. VPN selects its
first capped rows. GPU selection prioritizes available
adapters. Sensor selection prefers available, diverse components: processor,
graphics, Wi-Fi/network, firmware/other device, then storage. Package/Tdie readings
precede cores and GPU edge readings precede hotspot/memory. Missing readings
fill shortages honestly. Selection never depends on a temperature's current
value. Sensor `previewName`, `kind`, `summaryGroup` and `summaryPriority` come
from C++ metadata; technical names and explanations stay in the full model.

Each source's observation time and failure state remain independent. Preview
caps do not truncate collection or change health calculations. Text, status
words, units and estimated-range markers keep their original meaning.

## In-surface details

`DetailsPane` is an overlay in the existing desktop surface. It does not create
a Window. Its Loader opens the requested full cached content; opening it does
not trigger new provider queries. Ordinary snapshots update existing delegates
without replacing the Loader or resetting the details Flickable. `contentY`
stays stable through value refreshes, subject to normal bounds when rows are
added or removed. The overview remains instantiated underneath.

Close, Escape and tapping the outside backdrop dismiss the pane. Focus returns
to the opening action. Keyboard scrolling works inside the pane, with its own
scroll position. Opening a different detail category starts at its top; closing
unloads detail content. These are deliberate navigation changes, separate from
automatic refresh.

## Reusable components

| Component | Contract |
| --- | --- |
| `PanelCard` | Title/accent and child content; flat overview mode uses restrained rails and spacing |
| `CompactUsageRow` | Shared CPU/RAM/DSK/GPU label, proportional meter, aligned percentage and optional adapter caption |
| `CompactSensorRow` | Friendly label with aligned value/status slots, including fan RPM |
| `UplinkOverview` | Local device/address plus bounded VPN rows and View All action |
| `HardwareOverview` | Bounded hardware summaries and View All with hidden-reading count |
| `WorkspaceOverview` | Compact greeting/device/uptime and Session Details action |
| `HealthOverview` | Two paths; table at sufficient width, labelled wrapping fields otherwise |
| `ActionButton` | Mouse/touch and keyboard action with an accessible button role and focus indication |
| `UsageMeter` | Finite percentage in 0–100; unavailable/invalid data has no fill |
| `MetricRow`, `DeviceRow`, `StatusBadge` | Full-detail data rows; status remains readable in words and color |

Presentation components do not query hardware or infer health. Data-bound text
is plain text. An unavailable reading must never look like a measured zero.
External names/addresses are shortened only in compact summaries; full cached
metadata is retained in details.

`HardwareModel` retains stable `cpu`/`memory` identities. Storage uses logical
system/home identities and combines them only when the filesystem relationship
is known. GPU, sensor, interface and VPN models reconcile stable source keys;
ordinary refreshes emit data changes rather than model resets. Workspace uses
fixed QObject properties. Source details are documented in
[hardware](HARDWARE_PROVIDER.md), [storage](STORAGE_PROVIDER.md),
[sensors/GPU](SENSORS_AND_GPU.md), [network](NETWORK_PROVIDER.md) and
[Workspace](WORKSPACE_PROVIDER.md).

## Theme and capture boundary

`CyberTheme` supplies embedded JetBrains Mono and the neon palette.
`CircuitBackdrop` displays the embedded wallpaper with proportional cropping.
Its confirmed provenance and owner-approved project distribution are recorded in
[the image notice](../qml/images/NOTICE.txt). The hologram surfaces use static
scan bands and edge shading; no timer-driven backdrop or system font installation is needed.
Meter updates change an existing fill's clip width. See [THEME.md](THEME.md)
and [FONT-LICENSE.md](FONT-LICENSE.md).

`redactIdentity` defaults false. Capture tools enable it to hide account/device
names and network addresses/targets. Synthetic fixture images are explicitly
identified; they are not live telemetry or native KDE/GNOME receipts. Live
captures and platform validation are documented separately in
[VALIDATION.md](VALIDATION.md).
