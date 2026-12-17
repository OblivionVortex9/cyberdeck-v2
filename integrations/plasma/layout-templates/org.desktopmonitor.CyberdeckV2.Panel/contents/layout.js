// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Cyberdeck v2 contributors
// Optional Add Panel template: never invoked by the installer or session HUD.

(function () {
    const widgets = [
        "org.kde.plasma.kickoff",
        "org.kde.plasma.icontasks",
        "org.kde.plasma.systemtray",
        "org.kde.plasma.digitalclock",
        "org.kde.plasma.showdesktop"
    ];
    // Validate before creating anything, so an incomplete Plasma installation
    // does not leave a half-populated panel behind.
    for (const plugin of widgets) {
        if (knownWidgetTypes.indexOf(plugin) < 0) {
            throw new Error("Cyberdeck v2 Panel requires the Plasma widget: " + plugin);
        }
    }

    const taskbar = new Panel();
    // Plasma chooses the screen and an available edge for this new panel.
    // Do not force an existing user's screen number or occupied bottom edge.
    taskbar.height = Math.max(36, Math.round(gridUnit * 2.5));
    taskbar.hiding = "none";
    taskbar.lengthMode = "fill";

    for (const plugin of widgets) {
        taskbar.addWidget(plugin);
    }
    // Default widget settings resolve applications on the current machine.
    // Existing panels and user-pinned launcher lists are never inspected.
})();
