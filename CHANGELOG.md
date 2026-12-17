# Changelog

## Unreleased

- Start installed monitoring automatically in the graphical session and retain
  login startup, with supervised renderer restart and ownership-safe removal.
- Remove terminal-bound launch steps from the installation instructions; normal
  setup, updates and uninstall coordinate the owned runtime automatically.

## 2.0.0-preview.1 — source preview

The first public source preview includes reproducible source downloads and
checksums. Native desktop validation remains bounded by the compatibility table
in [README.md](README.md). The owner confirmed ChatGPT wallpaper generation and
approved project distribution on 2026-12-17; see [NOTICES.md](NOTICES.md).

- Native desktop UI in C++17/QML with responsive hologram panels and bundled fonts.
- Automatic CPU, memory, disk I/O, storage capacity, GPU, temperature, fan,
  network/VPN and current-session discovery.
- Bounded summaries and stable in-surface detail views.
- Independent KDE Plasma and GNOME taskbar integrations with guarded restoration.
- Per-user installation, startup, diagnostics, updates and source-independent removal.
- Apache 2.0 code licensing, user-facing guides, explicit backend checks,
  distro CI configuration and deterministic source archives.
- Qt 6.4-compatible GNOME activation argument quoting, preserving literal user
  paths and the existing escaping behavior.
- Explicit buffered-write error checks before atomic commits, preserving
  installer and desktop-activation rollback behavior on Qt 6.4.

Implementation checkpoints and verification receipts are indexed in
[the documentation](docs/README.md).
