#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'USAGE'
Usage: scripts/uninstall.sh [--prefix ABSOLUTE_DIRECTORY] [--data-home ABSOLUTE_DIRECTORY]
                            [--config-home ABSOLUTE_DIRECTORY] [--files-only]

Run the installed manager to remove the current user's owned HUD files and
session integration. An owned v2 taskbar activation is restored first. Use the
same prefix/data/config overrides as installation.
The installed bin/desktop-monitor-manage can also run uninstall directly,
without keeping this source checkout or its build directory.
USAGE
}

fail() { printf '%s\n' "$*" >&2; exit 1; }

prefix=""
manager_args=()
files_only=0
while (($#)); do
    case "$1" in
        --prefix|--data-home|--config-home)
            (($# >= 2)) || fail "Missing value for $1."
            [[ "$2" == /* ]] || fail "$1 must be an absolute directory."
            [[ "$1" != --prefix ]] || prefix="$2"
            manager_args+=("$1" "$2")
            shift 2
            ;;
        --files-only) files_only=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) fail "Unknown argument: $1. Run scripts/uninstall.sh --help." ;;
    esac
done

if [[ -z "$prefix" ]]; then
    [[ "${HOME:-}" == /* ]] || fail "Cannot resolve the default install directory. Supply --prefix explicitly."
    prefix="$HOME/.local/lib/desktop-monitor-v2"
fi

manager="$prefix/bin/desktop-monitor-manage"
[[ -f "$manager" && -x "$manager" && ! -L "$manager" ]] \
    || fail "No installed manager found at $manager. Supply the installation's --prefix."
# Earlier file-only managers predate taskbar activation. Keep their ordinary
# uninstall path working; current managers perform a no-op when no activation
# receipt exists, including on GNOME and headless sessions.
manager_help="$("$manager" --help)"
if [[ "$manager_help" == *session-start* ]]; then
    if ((files_only)); then
        exec "$manager" uninstall "${manager_args[@]}" --files-only
    fi
    # Stop supervision before restoring taskbar settings or deleting payloads.
    exec "$manager" uninstall "${manager_args[@]}"
fi
if ((files_only)); then
    exec "$manager" uninstall "${manager_args[@]}"
fi
if [[ "$manager_help" == *revert-taskbar* ]]; then
    "$manager" revert-taskbar "${manager_args[@]}"
else
    # Retain compatibility with earlier desktop-specific and file-only managers.
    if [[ "$manager_help" == *revert-gnome* ]]; then
        "$manager" revert-gnome "${manager_args[@]}"
    fi
    if [[ "$manager_help" == *revert-plasma* ]]; then
        "$manager" revert-plasma "${manager_args[@]}"
    fi
fi
exec "$manager" uninstall "${manager_args[@]}"
