# Automatic per-user Workspace

Task 6 removes the last runtime examples. Each user who builds/runs the repo
gets their own account, device and system data without editing names or paths.
The app does not install dependencies, create an account, change a hostname,
set the system clock or write settings as part of discovery.

## Identity and device

The companion asks `getpwuid_r(geteuid())` for the account the app is actually
running under. The first GECOS/comment field supplies a display name when
present; otherwise the login name is used. USER, LOGNAME and SUDO_USER do not
select another identity. An app launched through sudo therefore describes
its effective account, not an inferred desktop user.

Only the login/display name is retained. Other account-comment fields, home,
shell, password fields and machine unique IDs are not returned in the protocol.
Text is bounded, trimmed and stripped of line/control characters; Unicode
and literal markup characters remain plain text. The lookup buffer is capped
at 64 KiB. The system hostname comes from QSysInfo::machineHostName, not a
repository constant. These use [Linux account lookup](https://man7.org/linux/man-pages/man3/getpwnam.3.html)
and [Qt system information](https://doc.qt.io/qt-6/qsysinfo.html).

Name-service lookups may involve OS-configured services such as LDAP/NIS.
The query runs in a separate companion with a two-second deadline, rather
than blocking the GUI or guessing from environment variables. No elevated
privileges or account-selection configuration is required. A missing account
record or hostname is explicitly unavailable; the greeting stays neutral.

## Uptime and local clock

System uptime uses CLOCK_BOOTTIME and includes time spent suspended. It is
time since system boot, not time since the application opened. If the boot
clock is unavailable, a bounded `/proc/uptime` parser is the fallback. Whole
seconds are displayed as days, hours, minutes and seconds; measured zero is
valid. Negative or malformed values do not become a plausible uptime.
See [Linux clock semantics](https://man7.org/linux/man-pages/man2/clock_gettime.2.html).

The controller updates local date/time once per second using QDateTime and
QLocale. Time is shown in 24-hour HH:mm:ss with local numeric formatting;
date follows the locale's short format. The timezone abbreviation and numeric
UTC offset make the timezone explicit. The clock is independent of identity
provider freshness. No account/filesystem lookup happens in this GUI timer.
Midnight, backward clock changes and locale behavior are tested without
changing the host clock.

## Snapshot and lifecycle

Account, device and uptime are sampled immediately and every five seconds.
Each field has independent availability/reason data; a normal partial failure
does not hide healthy fields. A failed whole-helper attempt invalidates all
three for that attempt. The helper returns typed JSON capped at 16 KiB, with
uptime as a decimal string to retain qint64 precision. Version, flags, fields,
lengths and numeric types are validated before the GUI model accepts data.
Names and hostname are not printed into native-test diagnostics.

The model rejects duplicate/older sequences, invalid timestamps, readings
older than 15 seconds and timestamps more than a second in the future.
Stale identity/uptime values become unavailable and retain an explanation;
the independent local clock can continue. Stop clears all active readings
and clock text. Restart preserves the model and QML objects. Generation
guards discard results already queued before stop or replacement.

Normal hung helpers are killed/reaped after their deadline. As with the
other companions, OS-level uninterruptible I/O can prevent a hard shutdown
deadline. No unrelated process is signaled.

## Preview privacy

The ordinary app defaults to showing current identity. Every capture-tool
mode sets an explicit `redactIdentity` property, replacing user/account/device
text with **hidden for capture** and hiding identity detail text. A visible
notice explains this. Actual uptime and clock stay live when monitoring is
started; no example identity is substituted. Network stays inactive in the
default live capture so private addresses are also kept out of committed
previews. These capture choices do not create persistent user preferences.

See [VALIDATION.md](VALIDATION.md) for three-pass results and platform limits.
Debian/Ubuntu are the intended baseline with the documented dependencies;
actual successful builds are listed separately rather than assuming all
Linux versions or identity-service configurations were tested.
