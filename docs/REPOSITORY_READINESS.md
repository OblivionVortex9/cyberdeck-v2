# Source repository cleanup — Task 20

This task prepares a user-facing source checkout and local source download.
It does not tag or publish a release. At this checkpoint the owner requested
that wallpaper redistribution permission remain unresolved. **Task 21 supersedes
that status:** the owner subsequently confirmed ChatGPT generation in their own
account and authorized project distribution. See the current
[notice](../NOTICES.md) and [Task 21 receipt](WALLPAPER_DISTRIBUTION.md).

## Cleanup

- Replaced the chronological README with installation, compatibility, usage,
  update and removal instructions. Added a documentation index, contributor
  guide and changelog; earlier verification receipts remain available.
- Applied the owner's selected Apache 2.0 license to original v2 code and
  documentation. The official license text matches the canonical SHA-256
  `cfc7749b96f63bd31c3c42b5c471bf756814053e847c10f3eb003417bc523d30`.
  `NOTICE`/`NOTICES.md` preserve explicit MIT and font-OFL notices and exclude
  the unresolved wallpaper from the code license.
- Removed the unused `ConnectionRow.qml` resource and unused `demoMode`
  forwarding properties. The installed desktop behavior is unchanged.
- Replaced a developer-name-specific negative test with the stable application
  ID contract. Added ignores for local CMake user presets and Finder metadata.
- Added `DM_LAYER_SHELL=AUTO|ON|OFF`. Installation requires the Qt 6 backend for
  KDE Wayland, selects OFF for GNOME, and detects other sessions automatically.
  Explicit configuration replaces stale cached selections. A requested backend
  with missing dependencies fails clearly.
- Added a deterministic Git-based source archive tool. It exports a selected
  commit, excludes untracked/ignored build material, preserves executable modes,
  prints a checksum and refuses dirty/broken Git state, unsafe output paths,
  existing outputs and an unrelated containing repository.
- Added read-only-permission CI with pinned actions and Ubuntu 24.04/OFF and
  Debian 13/ON configurations, complete tests and a Git-free source build. This
  workflow is configured; it has not been executed on a remote service here.

## Verification

All three fresh passes passed against the same 171 code/build/integration/test/
workflow files, which remained unchanged through verification. The local
environment was Debian 13, Qt 6.8.2 and GCC 14.2. Logs are retained under
`build/verification/task-judABzh3`.

| Pass | Build | LayerShellQt | Suites | Passing entries | Failures/skips | Test time |
| --- | --- | --- | --- | --- | --- | --- |
| 1 | Debug | Required ON | 19 | 647 | 0 / 0 | 123.20 s |
| 2 | Release | OFF | 19 | 647 | 0 / 0 | 83.84 s |
| 3 | Debug | Required ON | 19 | 647 | 0 / 0 | 123.13 s |

Configure logs confirmed the actual backend was included for passes 1/3 and
excluded for pass 2. Separate configure checks confirmed AUTO fallback,
required-ON refusal with dependencies deliberately unavailable, and invalid
option refusal.

Focused checks passed 32 installer-dispatch cases and 23 real-Git archive
cases, with no failures or skips. Archive tests include reproducible bytes and
content, modes, ignored builds, chosen refs, staged/unstaged/untracked changes,
corrupt index, output collisions, symlinks and the containing-repository guard.
Backend tests verify actual configure arguments, environment overrides,
invalid-value refusal and replacement of an opposite stale cache setting.

An isolated precommit source fixture, extracted without `.git` into a path
containing spaces, Unicode and percent signs, built Release with tests and
LayerShellQt disabled. Its staged payload contained exactly 24 files. Staged
and installed self-tests, explicit per-user installation and source-independent
uninstall passed. The compiled product files match the cleanup source; the
archive-status guard was strengthened afterward and covered by its own tests.
The environment used local Qt 6.8.2; this is not an executed Ubuntu/Qt 6.4 run.

Before/after checks matched v1's 72 tracked entries, 16 installed configuration
entries, six referencing configuration files and 75 original theme/shell files
or symlink targets. V1 remains clean at `cd3e944`; its HUD and the existing v2
native desktop service remain active. The host's KDE taskbar activation stays
applied with the same selected v2 theme/shell. No host installation was updated.

Shell syntax, README shell snippets, current document file links and whitespace
checks passed. The CI's embedded shell steps were syntax-checked; no local YAML
parser or remote workflow execution is claimed.

A bounded pattern scan of the 19 pre-cleanup commits/485 blobs and current
files found no recognizable private keys, access tokens, embedded passwords or
personal configuration files. Binary history comprised PNGs and fonts; metadata
checks found no sensitive patterns. Current screenshots are redacted fixtures.
This is a repository hygiene check, not a comprehensive security certification.

## Distribution boundary

The source archive and Git bundle are generated from the completed clean commit.
Build trees, private runtime packages, live captures and verification logs stay
outside downloads. Local evidence is retained under `../../work/task20-readiness`
and `../../work/task20-download`, relative to the checkout; build/test logs are
under the ignored `build/verification` directory.

At the Task 20 checkpoint, wallpaper distribution permission was unresolved.
The owner's subsequent Task 21 confirmation and authorization supersede that
status; see the current [NOTICES.md](../NOTICES.md).
Native platform coverage remains as recorded in the earlier
[GNOME](GNOME_TASKBAR.md) and [Plasma](PLASMA_ACTIVATION.md) receipts. This cleanup
does not establish new physical Ubuntu, X11, multi-monitor or fractional-scaling
validation and does not activate or install desktop changes on the host.
