# Linux hardware provider

Task 3 connects one provider with two live measurements: system CPU utilization
and memory usage. It uses ordinary read-only access to `/proc/stat` and
`/proc/meminfo`, automatically on each computer. There are no stored usernames,
hostnames, addresses, device paths, shell commands or administrator requirements.
Missing/restricted procfs files result in explicit unavailable readings.
Task 4 adds a separate [storage provider](STORAGE_PROVIDER.md); the CPU/memory
provider described here continues to run independently.

## Measurement definitions

- **CPU:** percentage of aggregate non-idle counter progress between two valid
  samples, averaged across logical CPUs. Idle and iowait count as non-busy;
  steal remains in non-idle time. The first eight known fields are summed;
  guest fields are already included in user/nice and are not added again.
  A first sample collects a baseline. Zero progress, counter regression
  (including a decreasing iowait counter), schema changes or malformed input
  make that interval unavailable. A valid new baseline allows later recovery.
- **Memory:** `(MemTotal − MemAvailable) / MemTotal × 100`. MemAvailable is the
  kernel's estimate of memory usable by new applications, including reclaimable
  memory. MemFree alone is not a memory-pressure measure. The detail shows
  estimated in-use and total GiB, using 1024-based byte units.

These definitions follow the [Linux procfs documentation](https://docs.kernel.org/filesystems/proc.html).
The kernel's [guest-time accounting](https://kernel.googlesource.com/pub/scm/linux/kernel/git/tip/tip/+/refs/heads/sched/core/kernel/sched/cputime.c)
records guest time within user/nice. These are system values exposed by procfs;
container-specific cgroup limits are not collected in this task.

No temperatures, fan speeds, GPU values, storage measurements or health ratings
are inferred from these two percentages. CPU activity and memory usage are not
temperature ratings.

## Data and freshness

`SystemSnapshot` contains a sequence, UTC collection time, independent CPU and
memory `HardwareReading` values, and memory byte counts. Each reading carries
availability, a percentage and an error/reason. Consumers must check availability;
zero is a valid measurement. The QML-facing model returns an invalid QVariant
for an unavailable percentage, so the meter shows Unavailable with no fill.

The model exposes two stable rows (`cpu`, `memory`) with `itemKey`, `displayName`,
`percentage`, `available`, `detail` and `observedAt` roles. Available observedAt
values are UTC; the panel's last-check text uses the user's local time. A failed
check clears that metric's value/timestamp immediately and retains its reason.
The panel shows last attempt time, not a claimed successful check.

Snapshots with duplicate/older sequences, missing timestamps, age over five
seconds or timestamps more than one second in the future are rejected. A
one-second freshness timer invalidates both readings after more than five
seconds without a fresh snapshot (or after a clock anomaly). The last-check
time remains visible. A new valid snapshot recovers the values. Stale values
are never displayed as current measurements.

## Threading and lifecycle

The worker creates its polling QTimer after it has moved to its QThread and
samples immediately, then once a second. All procfs file I/O and parsing occur
there in the running application. Only the CPU aggregate line is needed, so
large CPU counts do not require reading an unbounded stat file. CPU line reads
are capped at 4096 bytes and meminfo at 64 KiB. Numbers, field counts, units,
duplicates and integer overflow are checked before calculating percentages.

The controller queues snapshots onto the GUI thread. Starting is idempotent;
stopping stops the worker timer, quits/joins the thread and deletes the worker.
A generation guard drops queued results from stopped or replaced workers.
Restarting establishes a new CPU baseline without replacing model rows.
The application stops monitoring on exit. No service or autostart is installed.

## Verification boundary

Fixture tests cover calculations, failure/recovery, read caps and lifecycle.
Native tests also collect actual `/proc` data and check that it reaches QML
without recreating rows or changing scroll position. The three clean pass
results and exact platform versions are recorded in [VALIDATION.md](VALIDATION.md).
Live checks establish behavior on the tested machine; Ubuntu and the minimum
Qt version still require separate platform runs.
