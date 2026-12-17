# Project workflow

This is an independent version 2 repository. Do not edit, install over, stop,
restart or reconfigure the version 1 desktop while working here.

- Implement one task at a time and record it in `docs/TASKS.md`.
- After each task, perform three independent verification passes. Use clean
  build directories, exercise the actual application code, and retain logs.
- If a code fix is needed, restart the three-pass sequence against the final
  code. Missing dependencies, skipped tests and failed runs are not passes.
- Use `scripts/verify.sh` for Debug, Release and repeated Debug verification.
- Report what was tested and any platform that was not actually exercised.
  Offscreen tests do not establish KDE/GNOME or Wayland/X11 integration.
- Keep changes portable across the declared Debian/Ubuntu baseline. Avoid
  usernames, machine names, IP addresses and device interfaces in defaults.
- Keep data collection off the interface thread. Use stable identities and
  incremental model changes. Do not invent sensor values or connection states.
- Desktop integration must use supported APIs and separate adapters. Do not
  replace distribution shell files or change the user's taskbar as a shortcut.
- Commit each completed, verified task. Do not publish a release or install
  desktop services as part of ordinary development validation.

The user's instructions take precedence over this workflow.
