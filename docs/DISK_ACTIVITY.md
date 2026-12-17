# Automatic disk activity — Task 15

The overview's **DSK** meter shows the busiest detected whole disk's current
I/O busy-time percentage. It measures activity across the system, rather than
the percentage of storage space occupied or the activity of one application.
Hardware **View All** includes each eligible disk's activity, sampling detail
and last check. The existing system/home filesystem capacity meters, used/total
GiB and user-available space remain in its separate **Storage** section.

For example, a filesystem can be 100% occupied while its disk is only 23.78%
busy during the latest interval. Those readings describe different things.
DSK would display `023.78%`; the capacity meter would display `100.00%`.

## Measurement and interpretation

Linux exposes cumulative disk counters through `/proc/diskstats`. DSK uses
statistic field 10, `io_ticks`, which counts device I/O time in milliseconds;
it does not use the following weighted-time field. See the kernel's
[I/O statistics field definitions](https://docs.kernel.org/admin-guide/iostats.html)
and [block statistics reference](https://docs.kernel.org/block/stat.html).

The provider compares successive counters for the same device:

```text
disk busy % = 100 × change in io_ticks / elapsed milliseconds
DSK        = maximum busy % among all eligible disks
```

Elapsed time uses `CLOCK_BOOTTIME`, which includes suspend. The default
sampling cadence is one second; intervals must be positive and no longer than
five seconds. The worker's configurable timer has a 20 ms minimum. A display
above 100% from coarse counter timing is capped at 100%, with the reason retained
in that disk's details. Percentages keep the shared two-decimal, zero-padded
format and 16-cell meter rules.

Busy time is neither transfer speed nor remaining capacity. It also does not
establish saturation or drive health. Kernel accounting can omit some time
during concurrent requests; this matters for devices such as NVMe that handle
parallel work. See the concurrency limitation under
[field 10](https://docs.kernel.org/admin-guide/iostats.html). A low reading
therefore cannot establish that an NVMe device has unused performance capacity.

## Automatic discovery and limits

The C++ worker discovers eligible devices from `/sys/class/block` for the
current Linux system. It accepts whole hardware-backed disks with a device
link, including supported SATA/SCSI, USB, NVMe and virtio disks exposed by a
virtual machine. It excludes partitions, stacked/pseudo devices, virtual block
devices and entries marked hidden, including hidden NVMe controller paths.
This avoids counting a partition or stacked representation as another disk.
The inventory is rediscovered for every sample; no device name, interface,
mount point, username or private home path is configured in defaults.

Identity combines the device number and canonical sysfs identity, plus
`diskseq` when exposed. An identity change establishes a new baseline. On kernels without `diskseq`,
identity falls back to the device number and canonical path; a missing or
decreasing counter also breaks continuity. A device name alone is never the
identity key. The provider
reads kernel metadata and counters only. It does not read disk contents,
serial numbers or WWNs, mount filesystems, write test data, or run a benchmark.

Discovery scans at most 4,096 inventory entries and retains at most 128 eligible
disks. The diskstats read is bounded at 1 MiB, with parser row/line limits and
strict numeric validation. Oversized or malformed data does not become a
partially trusted activity summary. Collection runs in its own worker thread,
independently of the filesystem-capacity probe, with no new external companion
or network operation.

## Unavailable data and refresh behavior

The first sample establishes a baseline and displays `N/A`. A valid second
sample can show activity, including a measured `000.00%` when the counter did
not increase. Missing counters, counter resets, identity changes and invalid or
overdue intervals also display `N/A` while a new baseline is established.
Suspend/resume gaps longer than five seconds are not presented as idle time.

The aggregate requires a valid current reading for **every eligible disk**.
Partial availability, truncated inventory or a collection error makes DSK
unavailable; it never averages the available subset or sums percentages from
different disks. Full details can still show independently valid disk rows.
An empty eligible inventory also displays `N/A` with an explanation.

The model rejects older sequences and stale/invalid timestamps. After more
than five seconds without a fresh check, readings lose their fill and become
unavailable. Stopping monitoring invalidates activity; restarting establishes
a new baseline. Generation checks discard results queued by an old worker.
Updates use stable row identities and incremental changes, preserving open
View All content, focus and valid scroll position.

## Verification

All 143 program, test and resource files were hashed before the final three
passes and matched afterward, including after installation. Each fresh build
ran all 14 CTest suites: 457 QtTest entries per pass including setup/cleanup,
with zero failures and zero skips.

| Pass | Fresh build | Full suites | Native KDE |
| --- | --- | --- | --- |
| 1 | Debug | 14/14; 69.19 s | Passed; 30 s refresh observations |
| 2 | Release | 14/14; 47.23 s | Passed; 30 s refresh observations |
| 3 | Debug | 14/14; 69.29 s | Passed; 30 s refresh observations |

The 32-entry disk suite covers the exact busy-time field versus weighted time;
malformed, duplicate, overflowing and oversized input; automatic whole-disk
selection, aliases and hidden/partition/pseudo exclusions; two-sample activity,
measured idle, bounds, resets, missing stats, hotplug and interval gaps;
aggregate validity, incremental identities, stale/stopped data and real worker
thread/timer shutdown. It uses temporary metadata/counter fixtures and does
not mutate host disks or networks.

The 78-entry layout suite includes DSK activity at `023.78%` while storage
capacity remains independently `100.00%`, unavailable activity with readable
capacity, every width/font variant, and stable pane/row/focus/scroll behavior
across updates. Existing wallpaper, percentage, pointer, provider and safe
installer regressions also pass. Public overview/detail images were regenerated
and visually inspected; they are synthetic/redacted test-host captures, not
live native screenshots or a full storage report for Lenovo.

A separate read-only observation used the actual compiled provider, monitor
and model on Lenovo. It automatically found one eligible disk, reported the
initial baseline as unavailable, and then delivered three valid activity
samples. No device contents, benchmark workload or network probes were used.
The observed code matches the final frozen source. Host device identities and
raw counter histories are not in public screenshots.

Three native KDE runs each exercised two starts/stops, immediate desktop
focus, normal-application focus preservation and 30 seconds of live refresh.
All completed without Show Desktop resets, renderer diagnostics or orphan
probes. Their own scripts and previous desktop state were restored.

The verified Release is installed and running. All eight installed payload
hashes match the stage and ownership manifest, and three installed self-tests
passed. The first post-install compositor inspection preceded mapping; bounded
read-only readback confirmed the settled Desktop role, no normal taskbar
window or startup focus stealing, and frame/client/work area equality at
1920 × 1036. This required no production-source change.

The v1 comparison is unchanged: 72 tracked entries, 16 installed entries and
four integration references; its repository remains clean at `cd3e944`.

Logs remain in `build/verification/task-Ct9GGBM2/`, the workspace's
`work/task15-ui-check/`, and
`work/show-desktop-fix/task15-native-{1,2,3}.jsonl`. Generated build/runtime logs
are not tracked in Git. The source hash manifest was checked again after
installation.

Tested native platform: Debian 13, Qt 6.8.2, Plasma/KWin 6.3.6 and LayerShellQt
6.3.4 on Lenovo. Physical Ubuntu/GNOME, X11 and multiple-monitor checks remain
separate. Offscreen layout/pointer tests and native role/focus checks do not
replace hands-on touchpad testing on other desktops or validate every possible
storage driver/topology.
