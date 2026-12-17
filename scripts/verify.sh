#!/usr/bin/env bash
set -euo pipefail
repo_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
layer_shell="${DM_LAYER_SHELL-AUTO}"
layer_shell="${layer_shell^^}"
[[ "$layer_shell" =~ ^(AUTO|ON|OFF)$ ]] || { printf 'DM_LAYER_SHELL must be AUTO, ON, or OFF.\n' >&2; exit 1; }
for dependency in cmake ninja c++ gio; do
    command -v "$dependency" >/dev/null 2>&1 || { printf 'Missing verification dependency: %s. See README.md.\n' "$dependency" >&2; exit 1; }
done
prepare() {
    mkdir -p "$repo_dir/build/verification"
    run_root="$(mktemp -d "$repo_dir/build/verification/task-XXXXXXXX")"
    printf 'pass\tbuild_type\tresult\n' > "$run_root/summary.tsv"
    printf 'Verification logs: %s\n' "$run_root"
}
validate() {
    [[ "$pass" =~ ^[123]$ && -f "$run_root/summary.tsv" ]] || { printf 'Invalid verification pass/root.\n' >&2; exit 1; }
    [[ "$(dirname -- "$run_root")" == "$repo_dir/build/verification" && "$(basename -- "$run_root")" =~ ^task-[[:alnum:]]{8}$ ]] || { printf 'Use a root created by --prepare.\n' >&2; exit 1; }
    build_type=Debug
    if [[ "$pass" == 2 ]]; then build_type=Release; fi
    pass_dir="$run_root/pass-$pass"
    runtime_dir="$run_root/runtime-$pass"
    cache_dir="$run_root/cache-$pass"
}
build_pass() {
    validate
    [[ ! -e "$pass_dir" ]] || { printf 'Verification requires a fresh build directory.\n' >&2; exit 1; }
    mkdir -p "$pass_dir" "$runtime_dir" "$cache_dir"
    chmod 700 "$runtime_dir"
    printf 'Pass %s/3: fresh %s build\n' "$pass" "$build_type"
    cmake -S "$repo_dir" -B "$pass_dir" -G Ninja -DCMAKE_BUILD_TYPE="$build_type" -DBUILD_TESTING=ON -DDM_LAYER_SHELL="$layer_shell" 2>&1 | tee "$pass_dir/configure.log"
    cmake --build "$pass_dir" --parallel "${DM_BUILD_JOBS:-2}" 2>&1 | tee "$pass_dir/build.log"
    touch "$pass_dir/.build-ready"
}
test_pass() {
    validate
    [[ -f "$pass_dir/.build-ready" && ! -e "$pass_dir/.test-started" ]] || { printf 'Build once, then test once per fresh pass.\n' >&2; exit 1; }
    touch "$pass_dir/.test-started"
    env QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software QSG_RENDER_LOOP=basic QML_DISABLE_DISK_CACHE=1 XDG_RUNTIME_DIR="$runtime_dir" XDG_CACHE_HOME="$cache_dir" \
        cmake -E chdir "$pass_dir" ctest --verbose --output-on-failure 2>&1 | tee "$pass_dir/test.log"
    grep -Eq '100% tests passed, 0 tests failed out of [1-9][0-9]*' "$pass_dir/test.log" || { printf 'No nonempty passing test suite was recorded.\n' >&2; exit 1; }
    if grep -Eq '([1-9][0-9]* skipped|\*\*\*Skipped|Not Run)' "$pass_dir/test.log"; then printf 'Skipped tests are not a verification pass.\n' >&2; exit 1; fi
    printf '%s\t%s\tPASS\n' "$pass" "$build_type" >> "$run_root/summary.tsv"
}
case "${1:-}" in
    --prepare) [[ $# == 1 ]] || exit 2; prepare; exit 0 ;;
    --build-pass|--test-pass)
        [[ $# == 3 ]] || { printf 'Usage: verify.sh --build-pass|--test-pass RUN_ROOT PASS\n' >&2; exit 2; }
        run_root="$2"; pass="$3"
        if [[ "$1" == --build-pass ]]; then build_pass; else test_pass; fi
        exit 0 ;;
    '') [[ $# == 0 ]] || exit 2 ;;
    *) printf 'Usage: verify.sh [--prepare | --build-pass RUN_ROOT PASS | --test-pass RUN_ROOT PASS]\n' >&2; exit 2 ;;
esac
prepare
for pass in 1 2 3; do build_pass; test_pass; done
printf 'All three independent verification passes passed.\nSummary: %s/summary.tsv\n' "$run_root"
