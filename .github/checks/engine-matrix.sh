#!/usr/bin/env bash
# Build and test the owned engine on a hosted Linux or macOS runner.
# Usage: engine-matrix.sh <Debug|Release> [<k>/<n>]
# Without a part, all tests run. The hosted jobs run one part each, see
# test-parts.cmake.
# Without ccache, for example in the Debug jobs on macOS, each build compiles all.
set -euo pipefail

mode="${1:-}"
case "$mode" in
  Debug|Release) ;;
  *)
    echo "Usage: engine-matrix.sh <Debug|Release> [<k>/<n>]" >&2
    exit 2
    ;;
esac
part="${2:-1/1}"
if [[ $# -gt 2 || ! "$part" =~ ^[1-9][0-9]?/[1-9][0-9]?$ || "${part%/*}" -gt "${part#*/}" ]]; then
  echo "Not a part: ${*:2}" >&2
  exit 2
fi

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
source "$repo_root/.github/checks/compile-cache.sh"
unset CMAKE_C_COMPILER_LAUNCHER
mkdir -p evidence/matrix
log="$repo_root/evidence/matrix/engine-${mode}.log"
: > "$log"

run_logged() {
  "$@" 2>&1 | tee -a "$log"
}

if ! bash "$repo_root/.github/checks/revision-guard.sh" "$repo_root" \
    "${CANDIDATE_REVISION:-}" "$log"; then
  exit 1
fi
revision="$(git rev-parse HEAD)"
tree="$(git rev-parse "HEAD^{tree}")"

cc_name="${CC:-cc}"
{
  echo "mode=${mode}"
  echo "os=$(uname -s)"
  echo "cc=${cc_name}"
  "${cc_name}" --version 2>&1 | head -n 2 || true
  cmake --version 2>&1 | head -n 1 || true
} | tee -a "$log"

build="build/engine-${mode}"
rm -rf -- "$build"
trap 'if [[ -n "${CMAKE_C_COMPILER_LAUNCHER:-}" ]]; then compile_cache_end > /dev/null || true; fi' EXIT
# "run_logged" starts a subshell, so it cannot set the environment of the builds.
compile_cache_start > "$repo_root/evidence/matrix/cache-${mode}.txt"
run_logged cat "$repo_root/evidence/matrix/cache-${mode}.txt"
if [[ "$mode" == Release && -n "${CCACHE_DIR:-}" ]]; then
  # In a subshell, because the test changes the variables of the cache.
  run_logged bash .github/checks/compile-cache-test.sh
fi
# No test builds with the flags and the directory of a Debug build. So this build does
# not use the cache, which costs time and gives nothing there.
launcher=()
[[ "$mode" == Release ]] || launcher=(-DCMAKE_C_COMPILER_LAUNCHER=)
run_logged cmake -S . -B "$build" -G Ninja \
  "-DCMAKE_BUILD_TYPE=${mode}" ${launcher[@]+"${launcher[@]}"} \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
run_logged cmake --build "$build"
# The Release tests build some programs of the engine with the objects of the cache. This
# check is only in the Release jobs, which have each compiler and are shorter.
if [[ "$mode" == Release ]]; then
  run_logged compile_cache_check "$build"
fi

junit="$repo_root/evidence/matrix/junit-${mode}.xml"
rm -f -- "$junit"
selection=()
division=()
kind="linux-${mode}"
if [[ "$(uname -s)" == Darwin ]]; then kind="macos-${mode}"; fi
# ctest starts the longest test first.
run_logged cmake "-DCOSTS=$build/Testing/Temporary/CTestCostData.txt" "-DKIND=$kind" \
  -P .github/checks/test-parts.cmake
if [[ "$part" != 1/1 ]]; then
  tests="$repo_root/evidence/matrix/all-tests-${mode}.txt"
  ctest --test-dir "$build" --show-only > "$tests"
  expression="$(cmake "-DTESTS=$tests" "-DPART=$part" "-DKIND=$kind" -P .github/checks/test-parts.cmake)"
  [[ -n "$expression" ]]
  division=("-DTESTS=$tests" "-DPART=$part" "-DKIND=$kind")
  selection=(--tests-regex "$expression")
fi
# One test for each processor: 4 on Linux and 3 on macOS. One after the other, the
# tests needed up to 1194 seconds (macOS Debug, run 51660951512). The Release tests on
# macOS wait most of the time: seven of them needed 56 seconds with 3 at a time and 37
# with 5 (run 51909157854). Debug keeps 3, because installed_schematic already needs up
# to 85 of its 180 seconds there.
jobs="$(getconf _NPROCESSORS_ONLN)"
if [[ "$(uname -s)" == Darwin && "$mode" == Release ]]; then
  jobs=5
fi
run_logged ctest --test-dir "$build" --parallel "$jobs" \
  --no-tests=error --output-on-failure \
  --output-junit "$junit" ${selection[@]+"${selection[@]}"}
run_logged cmake -DJUNIT="$junit" -DPLATFORM=posix -DSYNTHETIC_ONLY=ON \
  ${division[@]+"${division[@]}"} \
  "-DRESULT=$repo_root/evidence/matrix/check-${mode}.json" \
  -P .github/checks/check-junit.cmake
run_logged compile_cache_end

cat > "$repo_root/evidence/matrix/meta-${mode}.json" <<EOF
{"schema":"copperline.engine-matrix.v1","revision":"${revision}","tree":"${tree}","worktree":"clean","mode":"${mode}","part":"${part}","platform":"posix","compiler":"${cc_name}"}
EOF
