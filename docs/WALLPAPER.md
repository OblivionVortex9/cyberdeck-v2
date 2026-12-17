# Embedded v1 wallpaper — Task 14

**Task 21 update:** on 2026-12-17 the owner confirmed generation in their own
ChatGPT account and authorized project inclusion/redistribution. The permission
uncertainty recorded below describes Task 14's earlier checkpoint and is now
superseded. See the current [image notice](../qml/images/NOTICE.txt) and
[distribution receipt](WALLPAPER_DISTRIBUTION.md). Image bytes are unchanged.

The native v2 desktop uses an unchanged copy of the v1 project wallpaper at
[`qml/images/CyberpunkNeon.png`](../qml/images/CyberpunkNeon.png). It replaces
the current procedural backdrop without changing telemetry collection, native
desktop roles, per-user discovery or version 1.

## Asset and provenance

| Item | Value |
| --- | --- |
| V1 project asset | `assets/wallpapers/CyberpunkNeon.png` |
| V1 source snapshot | `cd3e944b120753c87b4f06837db3ae48bb08a1de` |
| Embedded v2 copy | `qml/images/CyberpunkNeon.png` |
| PNG dimensions | 1672 × 941 pixels |
| File size | 1,792,706 bytes |
| SHA-256 | `92c160d8dabf518dbe017401b1ace6380245d59d675a6365f0fdae5053184cc0` |

The copy retains the original file bytes and metadata. The
[image notice](../qml/images/NOTICE.txt) records the v1 snapshot source and its
earlier asset record. That source location identifies the snapshot, not original
authorship or ownership. The notice also distinguishes retained C2PA metadata
from an independently verified signature or generation history.

No separate image license accompanied the v1 asset, and this copy assigns no
new license or authorship claim. The bundled JetBrains Mono font license
applies to those fonts, not this wallpaper. Consult the retained image notice
for the factual provenance rather than inferring an image license from the
font or a metadata name.

## Rendering and portability

[`CircuitBackdrop.qml`](../qml/CircuitBackdrop.qml) loads the image from the
embedded Qt resource. The Image is centered horizontally and vertically with
`PreserveAspectCrop`: it preserves the aspect ratio, fills the available
surface and crops edges as needed. Different output shapes can show different
portions of the same picture without stretching it.

The parent is clipped and uses the theme's dark background as the fallback
while loading or if the image cannot be decoded. Asynchronous loading, caching,
smoothing and mipmaps are enabled. The PNG is static; telemetry updates do not
change its source or run a background animation.

The installed renderer does not read a developer's home directory, the v1
checkout or an external wallpaper file. Users downloading the v2 repo receive
the embedded asset through the normal build. No Plasma wallpaper, theme or
panel setting is changed. Stopping v2 reveals the existing desktop underneath;
version 1 files, configuration and services remain independent and untouched.

## Related labels

The friendly sensor preview uses `Cooling Fan`. This capitalization does not
change the full technical sensor name, fan speed, availability or status.

Uplink's **Local adapters** lists OS-reported non-loopback interfaces, including
physical adapters and virtual bridges/tunnels when reported. It does not mean
that each row is another computer or VPN peer. An adapter's Link up state is
separate from VPN-provider presence and the Local/Internet reachability checks.
The current device supplies those names and addresses automatically; no private
addresses or machine-specific examples are needed in this documentation.

## Verification

All 135 program, test and resource files were hashed before the final three
passes and matched afterward, including after installation. Each fresh build
ran all 13 CTest suites: 424 QtTest entries per pass including setup/cleanup,
zero failures and zero skips.

| Pass | Fresh build | Full suites | Native KDE |
| --- | --- | --- | --- |
| 1 | Debug | 13/13; 67.97 s | Passed; 30 s refresh observations |
| 2 | Release | 13/13; 46.40 s | Passed; 30 s refresh observations |
| 3 | Debug | 13/13; 67.76 s | Passed; 30 s refresh observations |

The 77-entry layout suite decodes the actual embedded PNG and checks the fixed
resource URL, Image Ready state, PreserveAspectCrop mode, full-surface bounds,
uniform aspect-preserving crop at 1920 × 1036,
390 × 844 and 1280 × 800. It checks the visible Cooling Fan label alongside
the existing friendly names. Existing precise percentages, modal pointer
interactions, scroll/delegate stability, redaction and responsive geometry
checks pass. Provider and safe installer regressions also pass.

Public overview/detail captures were regenerated and visually inspected.
They are synthetic/redacted test-host images, not live native screenshots.
The original PNG and copied file remain byte-identical with the SHA-256 above.
The dark fallback and static loading configuration were also reviewed in QML;
the valid-asset test does not simulate a corrupt image.

Three actual KDE runs each exercised two starts/stops, immediate desktop
focus, ordinary-application focus preservation and 30 seconds of live refresh.
There were no Show Desktop resets, renderer diagnostics or orphan probes;
their own scripts and previous desktop state were restored.

The verified Release is installed and running on Lenovo. All eight installed
payload hashes match the stage and ownership manifest, and three installed
self-tests passed. KWin confirms Desktop role, no normal taskbar window or
startup focus stealing, and frame/client/work area equality at 1920 × 1036.
The existing Plasma wallpaper selection still names its original image.

The v1 comparison is unchanged: 72 tracked entries, 16 installed entries and
four integration references; its repository is clean at `cd3e944`. The original
wallpaper bytes remain unchanged. The native runtime uses only the embedded
copy and needs no v1 checkout or developer home path.

Logs are retained in `build/verification/task-VjZHEPp8/`, the workspace's
`work/task14-ui-check/`, and
`work/show-desktop-fix/task14-native-{1,2,3}.jsonl`. Generated build/runtime
logs are not tracked in Git. Historical Task 9–13 receipts describe their own
frozen source versions; earlier procedural backgrounds are not current behavior.

Tested native platform: Debian 13, Qt 6.8.2, Plasma/KWin 6.3.6 and LayerShellQt
6.3.4 on Lenovo. Physical GNOME, X11 and multiple-monitor validation remain
separate. Offscreen image/layout tests and native role/focus checks do not
replace hands-on pointer/touchpad testing on other desktops.
