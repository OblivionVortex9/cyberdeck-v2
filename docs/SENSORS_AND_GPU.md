# Automatic cooling and graphics telemetry

Task 5 adds independent two-second providers for sensor readings and GPU
activity. The app discovers standard Linux device metadata automatically.
No usernames, card numbers, sensor numbers or driver installation commands
are stored in user defaults. All access is read-only; no fan control, power
setting or driver/module changes are performed.

## Temperature and fan readings

The sensor companion scans hwmon class devices and supplements thermal zones
where they are not proven mirrors. IDs use resolved device identity and channel
rather than labels, values or changing hwmon/card enumeration. Number alone
does not establish whether a sensor measures a CPU, GPU or another component.
Known driver categories have readable names while retaining the reported
driver/label and source in their explanations.
Wi-Fi adapter temperature is a reported hardware sensor on the adapter; it
does not measure Wi-Fi speed, signal strength or connection quality.

Standard temperature inputs are millidegrees Celsius and fan values are RPM.
Zero/negative Celsius and zero RPM can be valid. Zero RPM is labeled Stopped,
without assuming a fan fault. Disabled, faulted, malformed or unsupported
conversion channels are unavailable with a reason. Some external ADC channels
require board-specific userspace conversion; raw voltage is not presented as
Celsius. These details follow the [hwmon ABI](https://docs.kernel.org/hwmon/sysfs-interface.html),
[vt1211 driver](https://docs.kernel.org/hwmon/vt1211.html) and
[it87 driver](https://docs.kernel.org/hwmon/it87.html) documentation.

Temperature state words have four colors: Normal green, Warm yellow, Hot
orange and Critical red. Reported limits are used where usable. With a high
limit, Warm begins 10°C below it and Hot at it; Critical uses the reported
critical limit. With only a critical limit, Warm/Hot begin 20/10°C below it.
A high limit alone does not establish a critical limit. Inconsistent limits
are identified rather than silently trusted.

Estimated guidance is marked `*` and explained, using the prior ranges:

| Category | Warm starts | Hot starts | Critical starts |
| --- | --- | --- | --- |
| CPU / GPU | 70°C | 85°C | 95°C |
| Storage sensor | 55°C | 65°C | 75°C |
| Firmware / ACPI | 65°C | 80°C | 95°C |
| Other sensor | 60°C | 75°C | 90°C |

Firmware trip limits remain reference information and use estimated guidance
so a very high firmware trip point does not delay the warning. For other
categories, estimates apply when usable reported limits are missing. These
are approximate application warnings, not manufacturer guarantees or a
hardware diagnosis. Sensor status explanations identify the actual basis.

The inventory is capped at 128 readings and 256 KiB of probe output. A cap
or collection failure is reported. Shared values or matching labels alone
never prove that two sensors are duplicates.

## GPU activity

The GPU companion discovers physical DRM devices using resolved identity.
`gpu_busy_percent` is read when a driver exposes it. Optional NVIDIA telemetry
is queried using an already installed `nvidia-smi`, with numeric PCI/UUID fields
and no shell command construction. The collector does not install vendor tools.
Normal PCI identity matches merge DRM/vendor aliases. An ambiguous UUID-only
vendor result is not appended as another physical adapter when NVIDIA DRM
devices already exist; usage remains unavailable if association is uncertain.
Headless NVIDIA inventory without DRM can use the reported UUID identity.

GPU usage is a sampled activity percentage from 0–100, not temperature or a
health score. Measured zero is shown as zero. Unsupported Intel/other driver
telemetry, missing optional tools or invalid data show Unavailable. An empty
inventory does not create a fake GPU. See [AMDGPU busy-percent semantics](https://docs.kernel.org/gpu/amdgpu/thermal.html)
and [NVIDIA query documentation](https://docs.nvidia.com/deploy/nvidia-smi/).

## Freshness and lifecycle

Both providers use their own worker and bounded helper processes. Default
query deadlines are two seconds; ordinary timed-out helpers are killed/reaped.
Optional NVIDIA collection has an 800 ms inner deadline. As with storage,
uninterruptible kernel I/O can prevent a hard shutdown deadline.

Models reject invalid, duplicate/old or delayed snapshots and expire after
more than ten seconds without fresh data. Existing rows become unavailable
on failures/staleness, with their reason visible. Valid inventories reconcile
only changed identities and preserve surviving delegates. Generation guards
discard results queued before stop/restart. No provider starts on AppModel
construction alone.

Fixture and actual-machine tests are recorded in [VALIDATION.md](VALIDATION.md).
Physical hardware/driver combinations beyond the tested machine are not
established by fixture tests.
