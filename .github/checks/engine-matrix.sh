#!/usr/bin/env bash
# Build and test the owned engine on a hosted Linux or macOS runner.
# Usage: engine-matrix.sh <Debug|Release|Debug-1|Debug-2>
#   Debug-1 and Debug-2 run the tests of one part each (sanitizer-parts.cmake). The
#   Debug tests need two times the time of the Release tests, so two Linux jobs run them.
# Without ccache, for example in the Debug jobs on macOS, each build compiles all.
set -euo pipefail

name="${1:-}"
part=""
case "$name" in
  Debug|Release) ;;
  Debug-1|Debug-2) part="${name#Debug-}" ;;
  *)
    echo "Usage: engine-matrix.sh <Debug|Release|Debug-1|Debug-2>" >&2
    exit 2
    ;;
esac
mode="${name%-?}"

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
source "$repo_root/.github/checks/compile-cache.sh"
unset CMAKE_C_COMPILER_LAUNCHER
mkdir -p evidence/matrix
log="$repo_root/evidence/matrix/engine-${name}.log"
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

build="build/engine-${name}"
rm -rf -- "$build"
trap 'if [[ -n "${CMAKE_C_COMPILER_LAUNCHER:-}" ]]; then compile_cache_end > /dev/null || true; fi' EXIT
# "run_logged" starts a subshell, so it cannot set the environment of the builds.
compile_cache_start > "$repo_root/evidence/matrix/cache-${name}.txt"
run_logged cat "$repo_root/evidence/matrix/cache-${name}.txt"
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
# The Release tests build the engine with the objects of the cache. This check is
# only in the Release jobs, which have each compiler and are shorter.
if [[ "$mode" == Release ]]; then
  run_logged compile_cache_check "$build"
fi

junit="$repo_root/evidence/matrix/junit-${name}.xml"
rm -f -- "$junit"
selection=()
part_options=()
if [[ -n "$part" ]]; then
  # The report must have each test of this part one time, and no other test.
  ctest --test-dir "$build" --show-only > "$repo_root/evidence/matrix/all-tests-${name}.txt"
  expression="$(cmake -DPRINT=ON -P .github/checks/sanitizer-parts.cmake)"
  [[ -n "$expression" ]]
  selection=(--tests-regex "$expression")
  [[ "$part" == 1 ]] || selection=(--exclude-regex "$expression")
  part_options=("-DPART=$part" "-DTESTS=$repo_root/evidence/matrix/all-tests-${name}.txt")
fi
# One test for each processor: 4 on Linux and 3 on macOS. One after the other, the
# tests needed up to 1194 seconds (macOS Debug, run 51660951512).
run_logged ctest --test-dir "$build" --parallel "$(getconf _NPROCESSORS_ONLN)" \
  --no-tests=error --output-on-failure \
  --output-junit "$junit" ${selection[@]+"${selection[@]}"}
run_logged cmake -DJUNIT="$junit" -DPLATFORM=posix -DSYNTHETIC_ONLY=ON \
  ${part_options[@]+"${part_options[@]}"} \
  "-DRESULT=$repo_root/evidence/matrix/check-${name}.json" \
  -P .github/checks/check-junit.cmake
run_logged compile_cache_end

cat > "$repo_root/evidence/matrix/meta-${name}.json" <<EOF
{"schema":"copperline.engine-matrix.v1","revision":"${revision}","tree":"${tree}","worktree":"clean","mode":"${mode}","part":"${part}","platform":"posix","compiler":"${cc_name}"}
EOF
