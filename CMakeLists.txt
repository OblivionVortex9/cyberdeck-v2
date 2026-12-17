cmake_minimum_required(VERSION 3.16)

project(DesktopMonitor VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.4 REQUIRED COMPONENTS Quick Network DBus)
qt_standard_project_setup()

qt_add_library(monitor_core STATIC
    src/AppModel.cpp
    src/AppModel.h
    src/SystemSnapshot.h
    src/LinuxSystemProvider.cpp
    src/LinuxSystemProvider.h
    src/HardwareModel.cpp
    src/HardwareModel.h
    src/HardwareMonitor.cpp
    src/HardwareMonitor.h
    src/DiskActivitySnapshot.h
    src/LinuxDiskActivityProvider.cpp
    src/LinuxDiskActivityProvider.h
    src/DiskActivityModel.cpp
    src/DiskActivityModel.h
    src/DiskActivityMonitor.cpp
    src/DiskActivityMonitor.h
    src/StorageSnapshot.h
    src/StorageProbe.cpp
    src/StorageProbe.h
    src/LinuxStorageProvider.cpp
    src/LinuxStorageProvider.h
    src/StorageModel.cpp
    src/StorageModel.h
    src/StorageMonitor.cpp
    src/StorageMonitor.h
    src/SensorSnapshot.h
    src/SensorProbe.cpp
    src/SensorProbe.h
    src/LinuxSensorProvider.cpp
    src/LinuxSensorProvider.h
    src/SensorModel.cpp
    src/SensorModel.h
    src/SensorMonitor.cpp
    src/SensorMonitor.h
    src/GpuSnapshot.h
    src/GpuProbe.cpp
    src/GpuProbe.h
    src/LinuxGpuProvider.cpp
    src/LinuxGpuProvider.h
    src/GpuModel.cpp
    src/GpuModel.h
    src/GpuMonitor.cpp
    src/GpuMonitor.h
    src/NetworkSnapshot.h
    src/NetworkTracker.cpp
    src/NetworkTracker.h
    src/LinuxNetworkProvider.cpp
    src/LinuxNetworkProvider.h
    src/NetworkModel.cpp
    src/NetworkModel.h
    src/NetworkMonitor.cpp
    src/NetworkMonitor.h
    src/VpnSnapshot.h
    src/LinuxVpnProvider.cpp
    src/LinuxVpnProvider.h
    src/VpnModel.cpp
    src/VpnModel.h
    src/OverviewRowsModel.cpp
    src/OverviewRowsModel.h
    src/WorkspaceSnapshot.h
    src/WorkspaceProbe.cpp
    src/WorkspaceProbe.h
    src/LinuxWorkspaceProvider.cpp
    src/LinuxWorkspaceProvider.h
    src/WorkspaceModel.cpp
    src/WorkspaceModel.h
    src/WorkspaceMonitor.cpp
    src/WorkspaceMonitor.h
)
target_include_directories(monitor_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(monitor_core PUBLIC Qt6::Core Qt6::Network Qt6::DBus)

qt_add_resources(monitor_core monitor_ui
    PREFIX "/DesktopMonitor"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/qml"
    FILES
        qml/qmldir
        qml/CyberTheme.qml
        qml/CircuitBackdrop.qml
        qml/images/CyberpunkNeon.png
        qml/images/NOTICE.txt
        qml/fonts/JetBrainsMono-Regular.ttf
        qml/fonts/JetBrainsMono-Bold.ttf
        qml/fonts/OFL.txt
        qml/DeckContent.qml
        qml/ActionButton.qml
        qml/SegmentedBar.qml
        qml/CompactUsageRow.qml
        qml/CompactSensorRow.qml
        qml/HardwareOverview.qml
        qml/UplinkOverview.qml
        qml/WorkspaceOverview.qml
        qml/HealthOverview.qml
        qml/HardwareDetails.qml
        qml/UplinkDetails.qml
        qml/DetailsPane.qml
        qml/PanelCard.qml
        qml/HologramSurface.qml
        qml/MetricRow.qml
        qml/StatusBadge.qml
        qml/UsageMeter.qml
        qml/DeviceRow.qml
        qml/SensorSection.qml
        qml/GpuSection.qml
        qml/NetworkSection.qml
        qml/HealthSection.qml
        qml/WorkspaceSection.qml
)

set(DM_LAYER_SHELL "AUTO" CACHE STRING "Qt 6 LayerShellQt backend: AUTO, ON (required), or OFF")
set_property(CACHE DM_LAYER_SHELL PROPERTY STRINGS AUTO ON OFF)
string(TOUPPER "${DM_LAYER_SHELL}" DM_LAYER_SHELL)
if(NOT DM_LAYER_SHELL MATCHES "^(AUTO|ON|OFF)$")
    message(FATAL_ERROR "DM_LAYER_SHELL must be AUTO, ON, or OFF.")
endif()
set(DM_HAVE_LAYER_SHELL 0)
if(NOT DM_LAYER_SHELL STREQUAL "OFF")
    # Ubuntu 24.04 supplies Qt 5 LayerShellQt under the same Debian package
    # name. Only the matching Qt 6 API can be linked to this Qt 6 renderer.
    find_package(LayerShellQt 6 QUIET)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(DM_WaylandClient QUIET IMPORTED_TARGET wayland-client)
    endif()
    if(TARGET LayerShellQt::Interface AND TARGET PkgConfig::DM_WaylandClient)
        set(DM_HAVE_LAYER_SHELL 1)
    elseif(DM_LAYER_SHELL STREQUAL "ON")
        message(FATAL_ERROR "DM_LAYER_SHELL=ON requires matching Qt 6 LayerShellQt and Wayland client development files (wayland-client.pc). GNOME/X11 builds may use OFF or AUTO.")
    endif()
endif()
message(STATUS "Native Qt 6 layer-shell backend: ${DM_HAVE_LAYER_SHELL} (DM_LAYER_SHELL=${DM_LAYER_SHELL})")
qt_add_library(monitor_desktop STATIC
    src/DesktopPolicy.cpp src/DesktopPolicy.h src/WaylandProbe.cpp src/WaylandProbe.h
    src/DesktopControl.cpp src/DesktopControl.h src/DesktopHost.cpp src/DesktopHost.h)
target_include_directories(monitor_desktop PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(monitor_desktop PUBLIC monitor_core Qt6::Quick Qt6::DBus)
target_compile_definitions(monitor_desktop PUBLIC DM_HAVE_LAYER_SHELL=${DM_HAVE_LAYER_SHELL})
if(DM_HAVE_LAYER_SHELL)
    target_link_libraries(monitor_desktop PRIVATE LayerShellQt::Interface PkgConfig::DM_WaylandClient)
else()
    message(STATUS "Native LayerShellQt backend unavailable; GNOME bridge/X11 remain separate native backends.")
endif()
qt_add_executable(desktop-monitor-v2 src/main.cpp src/InstallationCheck.cpp src/InstallationCheck.h)
target_link_libraries(desktop-monitor-v2 PRIVATE monitor_desktop)
qt_add_executable(desktop-monitor-storage-probe src/storage_probe_main.cpp)
target_link_libraries(desktop-monitor-storage-probe PRIVATE monitor_core)
qt_add_executable(desktop-monitor-sensor-probe src/sensor_probe_main.cpp)
target_link_libraries(desktop-monitor-sensor-probe PRIVATE monitor_core)
qt_add_executable(desktop-monitor-gpu-probe src/gpu_probe_main.cpp)
target_link_libraries(desktop-monitor-gpu-probe PRIVATE monitor_core)
qt_add_executable(desktop-monitor-workspace-probe src/workspace_probe_main.cpp)
target_link_libraries(desktop-monitor-workspace-probe PRIVATE monitor_core)
set(monitor_probes desktop-monitor-storage-probe desktop-monitor-sensor-probe desktop-monitor-gpu-probe desktop-monitor-workspace-probe)
add_dependencies(desktop-monitor-v2 ${monitor_probes})
qt_add_executable(desktop-monitor-manage src/install_manager_main.cpp src/InstallManager.cpp src/InstallManager.h
    src/PlasmaActivation.cpp src/PlasmaActivation.h src/GnomeActivation.cpp src/GnomeActivation.h
    src/SessionLifecycle.cpp src/SessionLifecycle.h src/DesktopControl.cpp src/DesktopControl.h)
target_link_libraries(desktop-monitor-manage PRIVATE Qt6::Core Qt6::DBus Qt6::Network)
include(cmake/Install.cmake)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Test)
    qt_add_library(monitor_test_host STATIC tests/DeckTestHost.cpp tests/DeckTestHost.h)
    target_include_directories(monitor_test_host PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries(monitor_test_host PUBLIC Qt6::Quick Qt6::Test)
    qt_add_resources(monitor_test_host monitor_test_ui
        PREFIX "/DesktopMonitorTests" BASE "${CMAKE_CURRENT_SOURCE_DIR}/tests/qml"
        FILES tests/qml/DeckTestWindow.qml)
    qt_add_executable(monitor_gnome_bridge tests/gnome/bridge.cpp)
    target_link_libraries(monitor_gnome_bridge PRIVATE Qt6::Core Qt6::Qml Qt6::Test)
    target_compile_definitions(monitor_gnome_bridge PRIVATE MONITOR_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME gnome_bridge COMMAND monitor_gnome_bridge)
    set_tests_properties(gnome_bridge PROPERTIES TIMEOUT 30)
    qt_add_executable(monitor_gnome_taskbar tests/gnome/taskbar.cpp)
    target_link_libraries(monitor_gnome_taskbar PRIVATE Qt6::Core Qt6::Qml Qt6::Test)
    target_compile_definitions(monitor_gnome_taskbar PRIVATE MONITOR_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME gnome_taskbar COMMAND monitor_gnome_taskbar)
    set_tests_properties(gnome_taskbar PROPERTIES TIMEOUT 30)
    qt_add_executable(monitor_desktop_policy tests/desktop.cpp)
    target_link_libraries(monitor_desktop_policy PRIVATE monitor_desktop Qt6::Test)
    add_test(NAME desktop_policy COMMAND monitor_desktop_policy)
    set_tests_properties(desktop_policy PROPERTIES TIMEOUT 30)
    # Explicit native-session regression only: never default CTest or Runtime install.
    qt_add_executable(monitor_kde_show_desktop tests/native/kde_show_desktop.cpp)
    target_link_libraries(monitor_kde_show_desktop PRIVATE Qt6::Core Qt6::DBus)
    qt_add_executable(monitor_smoke tests/smoke.cpp)
    target_link_libraries(monitor_smoke PRIVATE monitor_core Qt6::Quick Qt6::Test)
    qt_add_executable(monitor_layout tests/layout.cpp)
    target_link_libraries(monitor_layout PRIVATE monitor_core Qt6::Quick Qt6::Test)
    qt_add_executable(monitor_capture tests/capture.cpp)
    target_link_libraries(monitor_capture PRIVATE monitor_core Qt6::Quick Qt6::Test)
    foreach(target monitor_smoke monitor_layout monitor_capture)
        target_link_libraries(${target} PRIVATE monitor_test_host)
    endforeach()
    qt_add_executable(monitor_hardware tests/hardware.cpp)
    target_link_libraries(monitor_hardware PRIVATE monitor_core Qt6::Quick Qt6::Test)
    qt_add_executable(monitor_storage tests/storage.cpp)
    target_link_libraries(monitor_storage PRIVATE monitor_core Qt6::Quick Qt6::Test)
    qt_add_executable(monitor_disk_activity tests/disk_activity.cpp)
    target_link_libraries(monitor_disk_activity PRIVATE monitor_core Qt6::Quick Qt6::Test)
    qt_add_executable(monitor_sensors tests/sensors.cpp)
    target_link_libraries(monitor_sensors PRIVATE monitor_core Qt6::Quick Qt6::Test)
    qt_add_executable(monitor_gpu tests/gpu.cpp)
    target_link_libraries(monitor_gpu PRIVATE monitor_core Qt6::Quick Qt6::Test)
    qt_add_executable(monitor_network tests/network.cpp)
    target_link_libraries(monitor_network PRIVATE monitor_core Qt6::Quick Qt6::Test)
    qt_add_executable(monitor_vpn tests/vpn.cpp)
    target_link_libraries(monitor_vpn PRIVATE monitor_core Qt6::Test)
    qt_add_executable(monitor_overview tests/overview.cpp)
    target_link_libraries(monitor_overview PRIVATE monitor_core Qt6::Gui Qt6::Test)
    add_test(NAME vpn_provider COMMAND monitor_vpn)
    add_test(NAME overview COMMAND monitor_overview)
    set_tests_properties(vpn_provider PROPERTIES TIMEOUT 30)
    set_tests_properties(overview PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
    qt_add_executable(monitor_workspace tests/workspace.cpp)
    target_link_libraries(monitor_workspace PRIVATE monitor_core Qt6::Quick Qt6::Test)
    qt_add_executable(monitor_install tests/install.cpp src/InstallManager.cpp src/InstallManager.h)
    target_include_directories(monitor_install PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(monitor_install PRIVATE Qt6::Core Qt6::Test)
    target_compile_definitions(monitor_install PRIVATE MONITOR_BUILD_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    add_dependencies(monitor_install desktop-monitor-v2 desktop-monitor-manage ${monitor_probes})
    foreach(target monitor_smoke monitor_layout monitor_capture monitor_hardware monitor_storage monitor_sensors monitor_gpu monitor_network monitor_workspace)
        add_dependencies(${target} ${monitor_probes})
    endforeach()
    add_test(NAME ui_smoke COMMAND monitor_smoke)
    add_test(NAME responsive_layout COMMAND monitor_layout)
    add_test(NAME hardware_provider COMMAND monitor_hardware)
    add_test(NAME storage_provider COMMAND monitor_storage)
    add_test(NAME disk_activity_provider COMMAND monitor_disk_activity)
    add_test(NAME sensor_provider COMMAND monitor_sensors)
    add_test(NAME gpu_provider COMMAND monitor_gpu)
    add_test(NAME network_provider COMMAND monitor_network)
    add_test(NAME workspace_provider COMMAND monitor_workspace)
    add_test(NAME user_install COMMAND monitor_install)
    set_tests_properties(user_install PROPERTIES TIMEOUT 240)
    qt_add_executable(monitor_plasma_activation tests/plasma_activation.cpp src/PlasmaActivation.cpp src/PlasmaActivation.h src/InstallManager.cpp src/InstallManager.h)
    target_include_directories(monitor_plasma_activation PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(monitor_plasma_activation PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
    target_compile_definitions(monitor_plasma_activation PRIVATE MONITOR_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME plasma_activation COMMAND monitor_plasma_activation)
    set_tests_properties(plasma_activation PROPERTIES TIMEOUT 30)
    qt_add_executable(monitor_gnome_activation tests/gnome_activation.cpp src/GnomeActivation.cpp src/GnomeActivation.h src/InstallManager.cpp src/InstallManager.h)
    target_include_directories(monitor_gnome_activation PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(monitor_gnome_activation PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
    target_compile_definitions(monitor_gnome_activation PRIVATE MONITOR_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME gnome_activation COMMAND monitor_gnome_activation)
    set_tests_properties(gnome_activation PROPERTIES TIMEOUT 30)
    qt_add_executable(monitor_session tests/session.cpp src/SessionLifecycle.cpp src/SessionLifecycle.h
        src/InstallManager.cpp src/InstallManager.h src/DesktopControl.cpp src/DesktopControl.h
        src/PlasmaActivation.cpp src/PlasmaActivation.h src/GnomeActivation.cpp src/GnomeActivation.h)
    target_include_directories(monitor_session PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(monitor_session PRIVATE Qt6::Core Qt6::DBus Qt6::Test Qt6::Network)
    target_compile_definitions(monitor_session PRIVATE MONITOR_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME session_lifecycle COMMAND monitor_session)
    set_tests_properties(session_lifecycle PROPERTIES TIMEOUT 45)
    qt_add_executable(monitor_script_dispatch tests/script_dispatch.cpp)
    target_link_libraries(monitor_script_dispatch PRIVATE Qt6::Core Qt6::Test)
    target_compile_definitions(monitor_script_dispatch PRIVATE MONITOR_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME taskbar_script_dispatch COMMAND monitor_script_dispatch)
    set_tests_properties(taskbar_script_dispatch PROPERTIES TIMEOUT 30)
    qt_add_executable(monitor_source_archive tests/source_archive.cpp)
    target_link_libraries(monitor_source_archive PRIVATE Qt6::Core Qt6::Test)
    target_compile_definitions(monitor_source_archive PRIVATE MONITOR_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME source_archive COMMAND monitor_source_archive)
    set_tests_properties(source_archive PROPERTIES TIMEOUT 30)
    set_tests_properties(ui_smoke responsive_layout hardware_provider storage_provider disk_activity_provider sensor_provider gpu_provider network_provider workspace_provider PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
        TIMEOUT 30
    )
endif()
