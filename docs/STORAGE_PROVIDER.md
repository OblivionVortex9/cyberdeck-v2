# Automatic storage usage

Task 4 monitors the mounted filesystems containing the system root (`/`) and
the current user's home directory. Qt resolves the home directory for the
current account inside the probe process. No username, disk interface, mount
path or administrator setup is stored in application defaults.

These are whole-filesystem measurements, not the size of a home folder or
an inventory of every drive. No files are traversed, modified or deleted.
There is no SMART health inference, removable-drive enumeration or automatic
mounting. Existing network-mounted home directories can trigger their normal
filesystem metadata access.

## Space definitions

Each query uses a fresh `QStorageInfo` instance, which resolves the containing
mounted volume and avoids reusing cached capacity information. A volume must
be valid and ready, have a mount point, positive total capacity and byte counts
in the range `0 ≤ available ≤ free ≤ total`.

- The meter is `(total − free) / total × 100`: space actually occupied.
- The detail shows used and total GiB, plus GiB **available to you**.
- User-available space can be smaller than total free space because of
  reservations or filesystem restrictions. That difference is not counted
  as occupied space. The displayed used and available figures therefore need
  not add up to the displayed total.
- A read-only filesystem can still have a valid usage measurement. Its
  read-only state is displayed explicitly; it is not shown as a failed check.

These values follow [Qt's QStorageInfo definitions](https://doc.qt.io/qt-6/qstorageinfo.html).
GiB uses 1024-based byte units. Invalid, inaccessible, unready or incoherent
results become Unavailable, never a plausible-looking zero or clamped value.
Zero used space and full capacity are both valid measurements.

## Shared and separate volumes

The model keeps the stable logical system row. If both valid readings report
the same mount point, nonempty device/filesystem type, subvolume and read-only
state, it displays **System & home storage** once. Otherwise it displays
separate System and Home rows. Device name alone cannot establish that two
mounts are the same; separate mounts/subvolumes stay separate. Unknown
identity metadata is allowed for an available reading but prevents merging.

The model only inserts/removes the home row during this reconciliation and
emits dataChanged for current values. It never resets the whole model. A
failed home check remains visible even if the previous successful check was
shared. Normal updates preserve existing delegates and scroll position;
changes in actual topology or availability can change content height.

## Collection, timeouts and lifecycle

Storage has its own worker/thread and five-second timer, with an immediate
first attempt. CPU/memory retain their one-second provider. The application
starts and stops both; constructing the models alone does not collect data.

`desktop-monitor-storage-probe` runs beside the main executable, under the
same user credentials. It uses Qt Core, queries the two locations, then returns
one typed JSON result. Counts are decimal strings to preserve full qint64
precision; binary identity fields use strict base64. Output is capped at
64 KiB and fields/types/version are validated before use. Stderr is discarded
rather than exposing diagnostic paths in the interface. Build dependencies
ensure the companion is created even when building only the app/test target.

The query deadline is two seconds. Failed/hung probes are killed and normally
reaped within one additional second. Linux uninterruptible kernel I/O can
prevent process reaping, so this is not a hard real-time deadline: shutdown
can still wait for an OS-stalled child. Ordinary hung-probe handling is tested.
There is no forced thread termination or signal sent to unrelated processes.

A missing companion, timeout, abnormal exit, malformed or oversized response
invalidates that attempt. A failed whole-pair probe makes both locations
unavailable; a normal response can report one healthy volume and one failure.
The next successful attempt recovers automatically.

## Data and freshness

Snapshots carry a sequence, UTC attempt time and independent readings with
availability, percentage, raw byte counts, identity, read-only flag and reason.
The GUI model checks numeric coherence and rejects duplicate/older sequences,
invalid timestamps, attempts older than 15 seconds and timestamps more than
one second in the future. A one-second timer expires readings after more than
15 seconds without a fresh attempt (or a clock anomaly). Old values lose their
fill and show Unavailable. Last-check time remains visible in local time.

Queued results from stopped/replaced workers are discarded by generation.
Restarting reuses the model and reestablishes current shared/split topology.
No services, autostart, settings files or taskbar changes are installed.

Fixture and live tests are recorded in [VALIDATION.md](VALIDATION.md). Actual
execution verifies the tested Debian machine; Ubuntu, Qt 6.4 runtime builds,
quota-specific filesystems and physical desktop integration still need their
own platform runs.
