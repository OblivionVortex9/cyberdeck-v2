# Public source preview — Task 22

The independent public repository is
[OblivionVortex9/cyberdeck-v2](https://github.com/OblivionVortex9/cyberdeck-v2).
The first downloadable release is a source preview, `v2.0.0-preview.1`.
The compatibility table and installation guide remain the supported entry points;
publication does not certify every Linux desktop configuration.

## Compatibility corrections

The first actual GitHub distro builds identified two compile-time Qt 6.4 issues.
GNOME retry argument quoting now materializes a mutable `QString` before calling
`replace()`. Its escaping order and literal-path behavior are unchanged. Tests
use the Qt 6.4-compatible explicit regular-expression overload of
`QTest::failOnWarning`; all warnings still fail their test.

The real write-limit regressions also exposed Qt 6.4's buffered-write handling:
`QSaveFile::commit()` can miss a late flush error. All three production atomic
writers now require a successful explicit `flush()` before committing. Failed
writes retain the original file and enter the existing rollback path. File
permissions and direct-write fallback protection remain unchanged; the real
write-failure tests remain intact.

The CI containers now use `C.UTF-8`. Their original `C` locale introduced a Qt
startup diagnostic into strict child-process output and interfered with GIO
launches of Unicode paths. The same existing tests reproduced those failures
under `C` and passed under `C.UTF-8`; no protocol assertions, path cases or
timeouts were weakened to make CI pass.

The archive command trusts exactly its mounted `GITHUB_WORKSPACE` through
process-scoped Git configuration. This handles container checkout ownership
without wildcard trust or changes to a user's global Git configuration.

## Validation

Three fresh local builds passed against the same frozen 171 application, QML,
build, test, script, integration and workflow files. The local toolchain was
Debian 13, Qt 6.8.2 and GCC 14.2. Tests ran sequentially after compilation ended.
Earlier failed, load-timeout or sandbox-restricted attempts are not counted.

| Pass | Build | LayerShellQt | Suites | Passing entries | Failures/skips | Suite time |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Debug | ON | 19 | 647 | 0 / 0 | 135.50 s |
| 2 | Release | OFF | 19 | 647 | 0 / 0 | 87.47 s |
| 3 | Debug | ON | 19 | 647 | 0 / 0 | 133.60 s |

The [completed distro CI run](https://github.com/OblivionVortex9/cyberdeck-v2/actions/runs/50044529133)
passed on source commit `09f800f032dd1c8f1550551c0edea9c2c1ead167`:

| Container | LayerShellQt | Suites | Suite time | Git-free source build, staging, self-test, isolated install/removal |
| --- | --- | --- | --- | --- |
| Ubuntu 24.04 / Qt 6.4 | OFF | 19 passed | 56.99 s | Passed |
| Debian 13 / Qt 6.8 | ON | 19 passed | 73.88 s | Passed |

Each CI job exported its exact source commit, rebuilt it with tests disabled,
staged 24 runtime files and exercised the staged binaries and installation
manager. The final documentation receipt does not alter that tested code.

The previous native Debian 13 / Plasma 6.3 and isolated GNOME 48.7 checks remain
bounded by their original receipts. Container and offscreen tests do not replace
physical Ubuntu, X11, multiple-monitor or fractional-scaling validation.

## Downloads and history

Release assets contain a deterministic source archive, a full development-history
Git bundle and SHA-256 checksums. No compiled Qt runtime or universal Linux binary
is advertised. The GitHub publication history starts with a source snapshot;
published and local source trees are compared by their Git tree hash. Original
development history is retained locally and in the bundle, without rewriting it.
The bundle is an archival checkout; use a GitHub clone for normal future updates.

The source archive includes the hologram panels, native taskbar adapters,
wallpaper, font and their notices. Original code uses Apache 2.0; the existing
OFL/MIT asset licenses and separate owner-approved wallpaper permission remain
in effect. See [NOTICES.md](../NOTICES.md).

## V1 preservation

Publication does not install, stop or reconfigure either desktop version. The
before/after comparisons match v1's 72 tracked entries, 16 installed configuration
entries, six referencing configuration files and 75 original theme/shell files
or symlink targets. V1 remains clean at `cd3e944`.
