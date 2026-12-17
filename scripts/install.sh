#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'USAGE'
Usage: scripts/install.sh [--prefix ABSOLUTE_DIRECTORY] [--data-home ABSOLUTE_DIRECTORY]
                          [--config-home ABSOLUTE_DIRECTORY]
                          [--build-dir DIRECTORY] [--jobs COUNT] [--no-taskbar]

Build the desktop-attached Release HUD and install it for the current user. Defaults are
resolved by the native installer: ~/.local/lib/desktop-monitor-v2 and the
current XDG data/config directories. Installs session autostart, without an
application-menu launcher or system service. No administrator access is required.
Also installs the native taskbar packages. Supported KDE Plasma sessions activate
the v2 style and stock-renderer shell package, preserving the existing panel
layout and v1 files; Plasma is briefly restarted. Supported GNOME Wayland sessions
enable the native taskbar, or queue activation for the next login when GNOME
needs to discover new extension code. Use --no-taskbar for file-only installation.
Other desktops and headless sessions keep their existing taskbar.

The build requires the Qt 6 layer-shell backend on KDE Wayland, disables it on
GNOME, and otherwise detects it automatically. Set DM_LAYER_SHELL=AUTO, ON or
OFF to override this choice explicitly.
USAGE
}

fail() { printf '%s\n' "$*" >&2; exit 1; }

repo_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="$repo_dir/build/install"
build_jobs="${DM_BUILD_JOBS:-2}"
manager_args=()
activate_taskbar=1

while (($#)); do
    case "$1" in
        --prefix|--data-home|--config-home)
            (($# >= 2)) || fail "Missing value for $1."
            [[ "$2" == /* ]] || fail "$1 must be an absolute directory."
            manager_args+=("$1" "$2")
            shift 2
            ;;
        --build-dir)
            (($# >= 2)) || fail "Missing value for --build-dir."
            [[ -n "$2" ]] || fail "--build-dir cannot be empty."
            build_dir="$2"
            shift 2
            ;;
        --jobs)
            (($# >= 2)) || fail "Missing value for --jobs."
            build_jobs="$2"
            shift 2
            ;;
        --no-taskbar) activate_taskbar=0; shift ;;
        -h|--help) usage; exit 0 ;;
        *) fail "Unknown argument: $1. Run scripts/install.sh --help." ;;
    esac
done

[[ "$build_jobs" =~ ^[1-9][0-9]*$ ]] || fail "Build jobs must be a positive integer."
[[ "$build_dir" == /* ]] || build_dir="$PWD/$build_dir"
if [[ ${DM_LAYER_SHELL+x} ]]; then
    layer_shell="${DM_LAYER_SHELL^^}"
else
    layer_shell=AUTO
    desktop_tokens=":${XDG_CURRENT_DESKTOP-}:"
    desktop_tokens="${desktop_tokens,,}"
    session_type="${XDG_SESSION_TYPE-}"
    if [[ "$desktop_tokens" == *:kde:* || "$desktop_tokens" == *:plasma:* ]]; then
        if [[ "${session_type,,}" == wayland ]]; then layer_shell=ON; fi
    elif [[ "$desktop_tokens" == *:gnome:* ]]; then
        layer_shell=OFF
    fi
fi
[[ "$layer_shell" =~ ^(AUTO|ON|OFF)$ ]] || fail "DM_LAYER_SHELL must be AUTO, ON, or OFF."
for dependency in cmake ninja c++; do
    command -v "$dependency" >/dev/null 2>&1 \
        || fail "Missing build dependency: $dependency. Install the documented dependencies in README.md."
done

# A private payload has a fixed relative layout, even if this build directory
# previously cached alternate GNUInstallDirs values for a direct CMake install.
cmake -S "$repo_dir" -B "$build_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DDM_LAYER_SHELL="$layer_shell" \
    -DCMAKE_INSTALL_BINDIR=bin -DCMAKE_INSTALL_DATAROOTDIR=share -DCMAKE_INSTALL_DATADIR=share
cmake --build "$build_dir" --target desktop-monitor-v2 desktop-monitor-manage --parallel "$build_jobs"

stage_dir="$(mktemp -d "$build_dir/.install-stage-XXXXXXXX")"
cleanup() {
    # Only this invocation's mktemp tree is removed. Never clean an install
    # prefix, shared data directory, source directory or another user's files.
    if [[ -n "$stage_dir" && -d "$stage_dir" && ! -L "$stage_dir" ]]; then
        rm -rf -- "$stage_dir"
    fi
}
trap cleanup EXIT
env -u DESTDIR -u CMAKE_INSTALL_MODE \
    cmake --install "$build_dir" --prefix "$stage_dir" --component Runtime
"$stage_dir/bin/desktop-monitor-manage" install --from "$stage_dir" "${manager_args[@]}"
if ((activate_taskbar)); then
    # The native plan validates session capabilities, installation ownership
    # and the current user's XDG roots. Never infer a desktop from a username,
    # machine name or a particular home-directory path.
    if "$stage_dir/bin/desktop-monitor-manage" taskbar-plan "${manager_args[@]}"; then
        if "$stage_dir/bin/desktop-monitor-manage" activate-taskbar "${manager_args[@]}"; then
            :
        else
            activation_result=$?
            if ((activation_result == 4)); then
                printf '%s\n' 'Installation is complete. GNOME taskbar activation will finish after you log out and sign in again.'
            else
                exit "$activation_result"
            fi
        fi
    else
        activation_result=$?
        if ((activation_result == 3)); then
            printf '%s\n' 'Taskbar activation is unavailable in this session; the native packages remain installed.'
        else
            exit "$activation_result"
        fi
    fi
fi
