#!/usr/bin/env bash
set -euo pipefail

usage() {
    cat <<'USAGE'
Usage: scripts/source-archive.sh --output ABSOLUTE.tar.gz [--ref COMMIT_OR_TAG]
                                 [--prefix DIRECTORY_NAME]

Archive one committed source tree from a clean Git checkout. The default ref is
HEAD and the default archive directory is cyberdeck-v2-<12-character-commit>.
The output must be outside the checkout and must not already exist. Ignored
build/cache files are never included. This creates a local archive only.
USAGE
}
fail() { printf '%s\n' "$*" >&2; exit 1; }

archive_output=""
archive_ref="HEAD"
archive_prefix=""
while (($#)); do
    case "$1" in
        --output|--ref|--prefix)
            (($# >= 2)) || fail "Missing value for $1."
            [[ -n "$2" && ! "$2" =~ [[:cntrl:]] ]] || fail "$1 needs a nonempty value without control characters."
            case "$1" in
                --output) archive_output="$2" ;;
                --ref) archive_ref="$2" ;;
                --prefix) archive_prefix="$2" ;;
            esac
            shift 2
            ;;
        -h|--help) usage; exit 0 ;;
        *) fail "Unknown argument: $1. Run scripts/source-archive.sh --help." ;;
    esac
done
[[ "$archive_output" == /* ]] || fail "--output must be an absolute path outside the checkout."
[[ "$archive_output" == *.tar.gz || "$archive_output" == *.tgz ]] || fail "--output must end in .tar.gz or .tgz."
for dependency in git gzip realpath mktemp sha256sum; do
    command -v "$dependency" >/dev/null 2>&1 || fail "Missing source-archive dependency: $dependency."
done

script_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)"
repo_root="$(git -C "$script_root" rev-parse --show-toplevel)" || fail "A Git source checkout is required to create a committed archive."
repo_root="$(realpath -- "$repo_root")"
[[ "$repo_root" == "$script_root" ]] \
    || fail "A standalone Git checkout is required; a containing repository will not be archived."
archive_status="$(git -C "$repo_root" status --porcelain=v1 --untracked-files=all)" \
    || fail "Cannot verify that the source checkout is clean."
[[ -z "$archive_status" ]] \
    || fail "Source checkout is dirty. Commit or stash tracked and untracked changes before creating an archive."
archive_commit="$(git -C "$repo_root" rev-parse --verify --end-of-options "$archive_ref^{commit}")" \
    || fail "The selected ref does not resolve to a commit."
[[ -n "$archive_prefix" ]] || archive_prefix="cyberdeck-v2-${archive_commit:0:12}"
[[ "$archive_prefix" =~ ^[[:alnum:]][[:alnum:]._-]*$ && "$archive_prefix" != . && "$archive_prefix" != .. ]] \
    || fail "--prefix must be one safe directory name, without slashes or traversal."
[[ ! -e "$archive_output" && ! -L "$archive_output" ]] || fail "The archive output already exists; it was not overwritten."
archive_output="$(realpath -m -- "$archive_output")"
case "$archive_output" in
    "$repo_root"|"$repo_root"/*) fail "The archive output must be outside the source checkout." ;;
esac
[[ ! -e "$archive_output" && ! -L "$archive_output" ]] || fail "The resolved archive output already exists; it was not overwritten."
archive_parent="$(dirname -- "$archive_output")"
mkdir -p -- "$archive_parent"
archive_temporary="$(mktemp "$archive_parent/.cyberdeck-source-XXXXXXXX.tar.gz")"
cleanup() {
    if [[ -n "$archive_temporary" && -f "$archive_temporary" && ! -L "$archive_temporary" ]]; then
        rm -f -- "$archive_temporary"
    fi
}
trap cleanup EXIT

# git archive reads only the selected committed tree, never a checkout glob.
# gzip -n removes wall-clock time and temporary filename from the gzip header.
git -C "$repo_root" -c tar.umask=0022 archive --format=tar --prefix="$archive_prefix/" "$archive_commit" \
    | env -u GZIP gzip -n -6 > "$archive_temporary"
chmod 644 -- "$archive_temporary"
# A same-directory hard link publishes atomically and refuses a concurrent
# existing destination. The user's old artifact is never overwritten.
ln -- "$archive_temporary" "$archive_output" || fail "Cannot publish the archive without replacing an existing file."
rm -- "$archive_temporary"
archive_temporary=""
printf 'Source commit: %s\nArchive: %s\n' "$archive_commit" "$archive_output"
sha256sum -- "$archive_output"
