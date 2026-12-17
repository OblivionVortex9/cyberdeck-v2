# Compact desktop overview — Task 11

The v2 desktop now follows v1's summary/detail hierarchy while retaining the
native C++/QML implementation. Version 1 is independent and untouched.

The main surface has four areas: Uplink on the left, one combined Hardware
section on the right, a small Workspace at the top center, and a two-target
Connection Health summary at the bottom center. At 1920 × 1036 logical pixels,
the populated overview fits without page scrolling and keeps a substantial
open center. Technical paragraphs, full address lists and overflow readings
are in View All rather than repeated on the desktop.

Hardware shows CPU/RAM, primary storage, at most two GPUs, three representative
temperatures and two fans. C++ selects useful sensor channels without guessing
component names from QML strings. Uplink shows the local device plus at most
six VPN entries. View All (+N) identifies additional readings/devices. Smaller
work areas and larger text use accessible scrolling layouts.

View All uses a pane inside the existing desktop surface, with the full cached
models. It does not create a normal application window or start new discovery.
Unchanged-key updates preserve delegate identity, open state, focus and scroll
position. Escape/Close returns focus to the opening control.

## Automatic VPN discovery

C++ adds independent, bounded Tailscale and NetworkManager observations on the
existing network worker thread. VPN queries cannot refresh stale peer data
through unrelated interface/health updates. Tailscale reports its local
connection and peers; NetworkManager contributes supported VPN/WireGuard
profiles and their own addresses. Generic TUN interfaces stay in raw adapter
details, avoiding the old duplicate Tailscale connection. Missing capabilities,
stopped backends, failures and stale observations do not become green Online.

Discovery reads metadata only: no LAN scans, credentials, network settings or
VPN activation/deactivation commands. D-Bus service autostart is disabled.
No account, hostname, interface, peer ID, address or display connector is
hardcoded. See [the network contract](NETWORK_PROVIDER.md) for capabilities and
the distinction between reported peer presence and service reachability.

## Verification

The final 133 program/test/resource files were hashed before verification and
matched afterward. Each clean pass ran all 13 CTest suites: 388 QtTest entries
including setup/cleanup, with zero failures or skips.

| Pass | Fresh build | CTest | Native KDE check |
| --- | --- | --- | --- |
| 1 | Debug | 13/13 passed; 62.52 s | Passed; 30 s of updates |
| 2 | Release | 13/13 passed; 34.12 s | Passed; 30 s of updates |
| 3 | Debug | 13/13 passed; 52.80 s | Passed; 30 s of updates |

The 41-entry layout suite covers bounded previews, strict containment and
overlap checks, open center space, multiple sizes/larger text, every View All
action, keyboard closing/focus return, redaction, and overflowing details.
Fixtures reach the existing valid source limits of 128 sensors and 64 raw
interfaces. Repeated same-key updates preserve exact scroll offsets and row
objects. Source insertion/removal/reordering and honest bounds clamping are
tested separately. The original two-pixel geometry tolerance and negative
clipping fixture remain.

VPN/overview fixtures cover provider states, literal presence values, self/peer
deduplication, null zero-peer maps, source limits, deadlines, in-flight stop,
profile-address isolation, independent freshness, summary selection and
incremental model identity. They do not disconnect the host's network.

Three actual KDE runs verified the desktop role, immediate focus eligibility,
ordinary-application focus preservation, two starts/stops per run and no Show
Desktop resets during the observations. All own scripts/state were restored,
with no renderer diagnostics or orphan probes. A separate live read-only
probe confirmed Tailscale availability on Lenovo: one connection and six peers;
NetworkManager was available with no curated VPN profiles. It saved no device
names, IP addresses or account metadata.

The tested Release payload is installed and running. All eight installed
payload hashes match the manifest/staged build, and three installed self-tests
passed. KWin confirms a desktop surface, no normal taskbar window or startup
focus stealing, and frame/client/work area equality at 1920 × 1036. The v1
before/after comparison is unchanged: 72 tracked entries, 16 installed entries
and four integration references, with a clean working tree at `cd3e944`.

Local evidence is retained in `build/verification/task-c70resFF/` and the
workspace's `work/task11-ui-check/`, `work/task11-vpn-live/` and
`work/show-desktop-fix/task11-native-{1,2,3}.jsonl`. Build/log artifacts are not
tracked in Git. Public overview/detail images are explicitly synthetic,
redacted test-host captures; they contain no live home/account/address data.

Tested platform: Debian 13, Qt 6.8.2, Plasma/KWin 6.3.6, LayerShellQt 6.3.4.
GNOME, X11, other compositors and multiple-monitor native checks remain
separate. Offscreen keyboard/scroll tests and compositor focus checks do not
replace hands-on pointer/touchpad testing on those devices. No native desktop
pixel screenshot is claimed by the fixture images.
