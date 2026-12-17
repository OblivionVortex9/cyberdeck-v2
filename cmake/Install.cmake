include(GNUInstallDirs)

# Keep every probe next to the application. Providers locate their companions
# relative to QCoreApplication::applicationDirPath(), not a user-specific path.
install(TARGETS desktop-monitor-v2 ${monitor_probes} desktop-monitor-manage
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    COMPONENT Runtime
)

set(monitor_gnome_uuid "cyberdeck-v2@desktopmonitor.local")
install(FILES
    "${PROJECT_SOURCE_DIR}/integrations/gnome/${monitor_gnome_uuid}/extension.js"
    "${PROJECT_SOURCE_DIR}/integrations/gnome/${monitor_gnome_uuid}/metadata.json"
    "${PROJECT_SOURCE_DIR}/integrations/gnome/${monitor_gnome_uuid}/taskbar.js"
    "${PROJECT_SOURCE_DIR}/integrations/gnome/${monitor_gnome_uuid}/stylesheet.css"
    "${PROJECT_SOURCE_DIR}/integrations/gnome/${monitor_gnome_uuid}/hologram.svg"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/gnome-shell/extensions/${monitor_gnome_uuid}"
    COMPONENT Runtime
)

set(monitor_plasma_theme "cyberdeck-v2-hologram")
set(monitor_plasma_theme_source "${PROJECT_SOURCE_DIR}/integrations/plasma/desktoptheme/${monitor_plasma_theme}")
set(monitor_plasma_theme_target "${CMAKE_INSTALL_DATADIR}/plasma/desktoptheme/${monitor_plasma_theme}")
install(FILES
    "${monitor_plasma_theme_source}/metadata.json"
    "${monitor_plasma_theme_source}/colors"
    "${monitor_plasma_theme_source}/plasmarc"
    "${monitor_plasma_theme_source}/NOTICE.txt"
    "${monitor_plasma_theme_source}/LICENSE.txt"
    DESTINATION "${monitor_plasma_theme_target}" COMPONENT Runtime)
install(FILES "${monitor_plasma_theme_source}/widgets/panel-background.svg"
              "${monitor_plasma_theme_source}/widgets/tasks.svg"
    DESTINATION "${monitor_plasma_theme_target}/widgets" COMPONENT Runtime)
foreach(variant solid opaque)
    install(FILES "${monitor_plasma_theme_source}/${variant}/widgets/panel-background.svg"
        DESTINATION "${monitor_plasma_theme_target}/${variant}/widgets" COMPONENT Runtime)
endforeach()

set(monitor_plasma_panel "org.desktopmonitor.CyberdeckV2.Panel")
set(monitor_plasma_panel_source "${PROJECT_SOURCE_DIR}/integrations/plasma/layout-templates/${monitor_plasma_panel}")
set(monitor_plasma_panel_target "${CMAKE_INSTALL_DATADIR}/plasma/layout-templates/${monitor_plasma_panel}")
install(FILES
    "${monitor_plasma_panel_source}/metadata.json"
    "${monitor_plasma_panel_source}/NOTICE.txt"
    "${monitor_plasma_panel_source}/LICENSE.txt"
    DESTINATION "${monitor_plasma_panel_target}" COMPONENT Runtime)
install(FILES "${monitor_plasma_panel_source}/contents/layout.js"
    DESTINATION "${monitor_plasma_panel_target}/contents" COMPONENT Runtime)

# A direct CMake install stages the native payload only. The per-user manager
# creates absolute, escaped per-user session integration and owns the manifest.
# No menu, service, autostart, active extension, Plasma style or panel layout is
# changed by staging. The optional packages are native files, not shell overrides.
