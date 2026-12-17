# Native desktop HUD checklist

Validate the installed interface in the actual graphical session. It is a
native desktop surface behind applications, with no application-menu launcher,
normal window frame, maximize control or windowed-app fallback. Window-based
harnesses belong only to test builds and are not installed.

The current validation machine is Debian 13/KDE 6 with Qt 6.8. Its results
apply only to the configuration in [VALIDATION.md](VALIDATION.md). Ubuntu
24.04+/GNOME 46+ native checks remain pending until someone can use that
session. Source/API checks and fixtures do not establish GNOME desktop behavior.

## Candidate gate for a legacy migration

Before replacing a schema 1 windowed preview, qualify the native candidate
without changing that legacy prefix or removing its menu/manifest. Install the
candidate at a separate private prefix, for example:

```bash
./scripts/install.sh --prefix "$HOME/.local/lib/desktop-monitor-v2-candidate"
```

Use that candidate's `bin/desktop-monitor-v2` path for every diagnostic and
native cycle below. This separate installation registers its own managed v2
session integration and, on GNOME, points the bridge at the candidate while
leaving the old windowed preview intact. Follow GNOME enable/discovery steps
before testing and verify that status identifies the candidate executable.
If another native installation already owns this session integration, the
manager refuses takeover; arrange a separate test session rather than forcing
an overwrite.

Complete all three cycles. While the old preview is intentionally retained,
its legacy menu entry is expected; check HUD taskbar/switcher exclusion now
and legacy-menu removal only after migration. If any cycle fails or remains
pending, keep the old installation and do not run the default installer
against it.

After all three cycles pass, stop the candidate and confirm shutdown. Remove
only the separate candidate through its own installed manager, using its
original roots. Then close the specific old v2 preview and run the default
installer against its original prefix/roots. Confirm the old menu/SVG are gone,
the new autostart is owned, and the installed native HUD passes its self-test
and starts with the expected executable identity. Version 1 stays untouched
throughout. Candidate removal must finish before the final install so it
releases the shared v2 autostart/bridge ownership.

## Prepare and record

For a first installation or after the legacy migration gate:

Install the [README prerequisites](../README.md#build-dependencies), then
run as the normal graphical-session user:

```bash
./scripts/install.sh
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-v2" --self-test
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-v2" --check-session
```

Substitute a custom prefix where applicable. See [INSTALLATION.md](INSTALLATION.md)
for roots, migration and GNOME setup. Installation registers XDG autostart but
does not start the HUD immediately. On GNOME, confirm extension discovery and
enablement; first installation may require logout/login. Copied files alone
are not evidence that the bridge is enabled or verified.

Keep version 1 running normally. Do not stop its service, edit its settings,
remove its files, change wallpaper/theme or reconfigure the panel to obtain a
pass. No Wi-Fi/VPN interruption, route change or service restart is required.
A later connectivity test needs the device user's agreement and local recovery
access because it can end remote testing.

Record commit, distribution, kernel and session:

```bash
git rev-parse HEAD
cat /etc/os-release
uname -r
printf 'Session: %s\nDesktop: %s\n' "$XDG_SESSION_TYPE" "$XDG_CURRENT_DESKTOP"
```

Also record desktop/Qt versions, resolution, scale, primary and connected
outputs, panel/dock position, reserved-space behavior and auto-hide mode.
Discovery must follow the current account/device/interfaces/gateway; do not
hardcode developer-specific values to make this test work.

## Three independent native cycles

Start each cycle from the real graphical session:

```bash
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-manage" session-start
```

The session controller returns after native readiness checks; no terminal
needs to remain open. Confirm the actual owned renderer through status/bridge
information, including its executable and PID.
Inspect an existing instance's status
and executable identity before stopping it. Repeated starts should not create
a second v2 HUD. Complete every row in each of three launches, then verify supervisor restart
before the next cycle. Record Pass, Fail or Not tested.
Skipped checks are not passes; after a bug fix repeat all three cycles.

| Check | Action and expected observation |
| --- | --- |
| Adapter | `--check-session` identifies the intended native backend, with no ordinary-window fallback. On GNOME, inspect bridge capabilities/errors as well as the backend label. |
| Desktop role | Inspect `--status` and native compositor surface/window information where available. Confirm desktop classification, visible surface and intended executable. A screenshot alone does not prove role. GNOME bridge status should confirm an owned desktop window and exclusion from window lists. |
| Behind applications | Open an ordinary application over the HUD. It stays above the HUD and remains usable. HUD updates/focus do not raise the HUD over applications or steal their focus. Leave version 1 running. |
| Show Desktop | Invoke the desktop's Show Desktop action, Meta+D on the KDE test session or its KGlobalAccel action. Immediately test HUD focus/input, then observe refresh while keeping unrelated applications idle. Record activation/mapping events alongside resets. Opening or switching to an application is expected to end Show Desktop; record that separately. See the KDE test rationale below. |
| Launcher/task exclusion | Confirm no normal HUD taskbar or Alt+Tab/window-switcher entry. After migration/native installation, confirm no v2 application-menu launcher and an owned XDG autostart entry with `NoDisplay=true`. During separate candidate qualification, the retained legacy preview menu is expected. |
| Panel/work area | Check every edge with the existing panel/dock in its usual mode. Reserved space and panel clicks remain usable; HUD content fits the discovered work area. Record auto-hide reveal/overlay behavior separately. The HUD must not change panel reservations. |
| Clicks/focus | Check that initial HUD mapping preserves an already active normal application's focus. After Show Desktop, immediately activate HUD controls, including **Show status explanations**; do not wait for refreshes before checking keyboard eligibility. Controls respond without opening a normal application window. Then click an application/panel and confirm normal focus; an application activation may correctly leave Show Desktop. |
| Refresh/scroll | Expand sensor explanations and scroll to a recognizable row partway down. Observe at least 30 seconds while values/timestamps refresh; also scroll slowly during refresh. There is no repeated jump to the top or forced scrolling when the list is unchanged. Note genuine device/list changes separately. |
| Long content | Read long sensor/device labels and explanations. Reach first and last content with wheel/touchpad and, with dashboard focus, arrows, Page Up/Down, Home and End. No clipped/unreachable bottom or horizontal trap. Few sensors mean limited long-list coverage; record that limitation. |
| Responsive layout | Observe the columns supported by the real work area: three at 1120 available grid pixels, two at 720, one below. Margins/scale affect available width. If other supported outputs/scales are available, record their reflow. Controlled 3/2/1 sizing and larger fonts are also tested in the test-only harness; do not claim unobserved native configurations. |
| Supervised restart | Save running `--status` and the verified owned renderer PID. Exercise a normal renderer exit and a crash separately; the supervisor must map a new owned native surface without a terminal, within its retry delay. Verify the replacement PID, executable and visible surface. This is a maintenance test, not a normal launch requirement. Version 1 stays unchanged. |
| Logs | Retain terminal diagnostics and relevant compositor/bridge errors. Explain startup refusal, missing capabilities and QML warnings; a failed bridge spawn or ordinary-window fallback is not a pass. |

```bash
"$HOME/.local/lib/desktop-monitor-v2/bin/desktop-monitor-v2" --status
```

For GNOME, see [bridge status instructions](GNOME.md#control-and-status).
The installer manages owned extension enablement; new code may require one login.
When nobody can complete a required session action, record it as pending.
Arrange logout/login with the device user rather than interrupting an active
session solely to finish a check.

## KDE Show Desktop regression test

Exercise the user-facing KDE action: the configured Meta+D shortcut or the
corresponding KGlobalAccel Show Desktop action. A short-lived direct
`/KWin` `showDesktop(true)` caller is not an equivalent native-action test.
On the Lenovo, a negative control reproduced an immediate reset when that
D-Bus caller exited. This repairs a proven test-control mistake; it does not
identify the cause of the earlier approximately 18-second reset.

Task 10 adds the explicit, test-only `monitor_kde_show_desktop` target.
Its final immediate-focus and startup-focus assertions passed three native
runs on Lenovo. Use a test-enabled build and the actual KDE graphical
session/session bus:

```bash
cmake -S . -B build/native-check -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/native-check --target desktop-monitor-v2 monitor_kde_show_desktop --parallel 2
./build/native-check/monitor_kde_show_desktop \
  --renderer "/absolute/path/to/desktop-monitor-v2" \
  > build/native-check/kde-show-desktop-run-1.jsonl
```

Choose a new log filename for each run. The helper emits title-free JSONL
trace/results to stdout. Its first child maps while a normal application is
active and must preserve that application's focus. It then invokes Show
Desktop, immediately checks HUD focus/input, observes 15 seconds of refresh
and stops the child. Its second child maps while Show Desktop is already true,
must accept immediate focus/input, refreshes for another 15 seconds and stops.
The total budget is 55 seconds. It restores the initial Show Desktop state through
the real KGlobalAccel action. It is not installed or included in default CTest,
because it changes the real desktop state and controls the selected test
renderer. Optional `--legacy-control` runs the old-caller negative control as a
separately classified diagnostic; that diagnostic is not a native-action pass.

Run this helper in a separate graphical test session without an active
installed v2 supervisor. It refuses an existing v2 instance and controls only
its own selected renderer children. Use the supervised-restart checks above
for an installed desktop. Normal users install through `scripts/install.sh`;
the development helper is not needed to keep Cyberdeck running. Version 1
does not need to be stopped or reconfigured.

Capture Show Desktop changes, active-window changes and surface map/remove
events with timestamps. Record client identity and whether a mapped window is
internal to KWin. Keep unrelated interactions and test-tool windows out of the
observation interval. A normal external client becoming active can change
Show Desktop; a reset alone does not establish a v2 renderer regression.

KDE intentionally leaves Show Desktop when an application is opened or switched
to. The user confirmed doing this during the recent tests, matching a trace
with KWin-owned internal UI and external application activation. That expected
interaction is separate from a renderer regression. The internal UI's exact
identity and the historical untraced reset are not retrospectively proven.
Those observations did not establish a renderer-driven Show Desktop reset.
Two later controlled installed-renderer lifecycle diagnostics preserved Show
Desktop, including startup, stop/restart and focus.

A separate production startup-input defect was then demonstrated by the
Wayland wire trace: keyboard mode None was committed initially, followed by a
late OnDemand request with no subsequent commit. Because layer-shell state is
double-buffered, an occluded surface could remain in mode None. The host now
sets OnDemand before first show and removes the `frameSwapped` gate. The new
test checks immediate focus/input so waiting for a later frame cannot conceal
that defect. KWin Bottom OnDemand does not automatically activate over an
existing normal application. This input fix does not change KDE's expected
exit from Show Desktop on application activation, and it is not established
as the cause of the historical approximately 18-second reset.

Task 9's receipt remains intact. Task 10 passed three clean Debug/Release/Debug
suite runs and three strengthened native runs; see the
[acceptance receipt](SHOW_DESKTOP.md). Development diagnostics were not counted
as acceptance. Physical GNOME/X11/multi-monitor validation remains separate.

## Observe automatic live data

Allow several refreshes in each cycle:

| Panel | Expected observation |
| --- | --- |
| Workspace | Current account/display name, device, advancing local clock and system uptime; no other developer's identity. |
| Hardware/storage | Initial CPU baseline followed by updates, live memory and current system/home mounts. Shared confirmed filesystems can use one combined row. Values/statuses remain aligned. |
| Graphics | Reported GPU and supported activity; unsupported telemetry has a reason rather than a fabricated measured zero. |
| Temperature & Fans | Readable temperatures, RPM and status words. Explanations identify reported limits or estimated guidance. No fixed sensor names/count are required. |
| Network | Current interfaces and addresses. Link state alone does not establish VPN backend or peer connectivity. |
| Connection Health | Latency/loss/outages/last success describe the named targets. Local gateway is discovered; Internet follows per-user settings, default `1.1.1.1`. Missing tools, permissions, gateway or blocked ICMP replies have appropriate diagnostics. |

Normal monitoring can send ICMP checks to displayed targets. Use the
[network contract](NETWORK_PROVIDER.md) to interpret reachability and outage
history. An explained unavailable hardware feature can be correct; record the
reason and capabilities exercised. Installation does not rewrite user network
settings.

## Keep evidence and limits

| Item | Result |
| --- | --- |
| Commit / program version / installed prefix | |
| Distribution / desktop / session / Qt | |
| Resolution / scale / primary output / panel mode | |
| Installed self-test / native capability check | |
| Cycle 1: role, stacking, work area, interaction, stop | |
| Cycle 2: role, stacking, work area, interaction, stop | |
| Cycle 3: role, stacking, work area, interaction, stop | |
| Hardware/network limits and skipped checks | |
| Failures, logs and reproduction steps | |

For failures, record action, expected/observed behavior, display state and
whether a refresh was occurring. Add screenshots/recordings when useful,
redacting account/device names and network addresses before sharing. Keep
version 1 preservation evidence with the native results.

Fixtures cover controlled provider failures, outages and GNOME API branches.
Offscreen Qt checks cover shared QML content, bindings, geometry and protocols
in a test-only window harness. GIO checks parse/dispatch isolated autostart
fixtures. They do not establish compositor desktop roles, Show Desktop, actual
panel reservations, pointer interaction or GNOME activation. Native observations
above complete that boundary. Debian/KDE results do not establish Ubuntu/GNOME,
other compositors/drivers, monitor arrangements or scales. Record all three
cycles on the co-founder's Ubuntu session before claiming it verified.
