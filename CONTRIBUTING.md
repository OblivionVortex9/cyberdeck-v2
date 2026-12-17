# Contributing

Build from source using the dependencies and supported desktop versions in
[README.md](README.md). Keep the C++ data collection separate from QML
presentation and use native, desktop-specific integration APIs.

Use automatic current-user/XDG and hardware discovery. Do not add machine
names, home paths, pinned application lists or network addresses specific to a
developer. Missing readings must stay unavailable rather than showing an
invented zero or health state. Preserve stable model identities and scroll
position across refreshes.

## Verification

```bash
./scripts/verify.sh
```

This performs three fresh Debug/Release/Debug builds and runs all suites.
Runtime sockets must be available for the local IPC tests. Do not count skipped
tests, missing dependencies or permission failures as successful runs. Native
stacking, focus and work-area behavior require separate graphical-session
checks; follow [DESKTOP_TESTING.md](docs/DESKTOP_TESTING.md).

The CI workflow validates distro build configurations and isolated tests. It
does not activate a desktop taskbar or establish physical GNOME/KDE behavior.
The maintained automated tests use fixtures; historical private compositor
harnesses are evidence, not shipped CI tooling.

For UI previews, use synthetic fixtures and redact identity and addresses.
Do not commit live desktop captures, user configuration, credentials, downloaded
dependencies, build products or private logs. Keep v1 files and installations
untouched. Record meaningful changes and validation in
[the task log](docs/TASKS.md) and [changelog](CHANGELOG.md).

## Source downloads

Use the Git-based source packaging script after committing the intended
changes. It exports a tracked commit rather than the working directory. A
source download must include applicable licenses and asset notices. The
wallpaper's confirmed provenance and owner-approved project distribution
permission are recorded in [NOTICES.md](NOTICES.md); retain that notice with copies.

```bash
./scripts/source-archive.sh --output /absolute/path/outside-the-repo/cyberdeck-v2.tar.gz
```

`--ref COMMIT_OR_TAG` selects a committed snapshot and `--prefix NAME` sets its
single archive directory. The tool refuses a dirty checkout, an output inside
the checkout or an existing destination. It requires Git and GNU coreutils/gzip;
the downloaded source itself builds without Git.
