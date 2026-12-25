#!/usr/bin/env bash
# Check the tests of engine/parts apart from the other tests.
# Usage:
#   parts.sh not-run <normal-log> <test-log>...
#     The local verifier leaves out engine/parts. Confirm that its build log says
#     NOT BUILT and NOT TESTED with the numbers of sources, tests and fuzz modes,
#     that it compiled no part source, and that no test log has a part case.
#   parts.sh run <build-directory>
#     Require a build with each part source. Run only the tests of the parts and
#     require every case.
#   parts.sh check <build-directory> <junit-report>
#     Require the same of a complete run of the tests that is in this report.
#   parts.sh hosted <copperline-executable>
#     Run the hosted scripts, such as board-demos.sh.
set -euo pipefail

root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
out="$root/evidence/parts"

fail() {
  echo "engine parts failure: $*" >&2
  exit 1
}
[[ $# -ge 2 ]] || fail "usage: parts.sh not-run|run|check|hosted <path>..."
list() { cmake "-DLIST=$1" -P "$root/.github/checks/parts.cmake" | tr -d '\r'; }

require_build() {
  local build="$1" commands="$1/compile_commands.json" source
  grep -Eq '^COPPERLINE_BOARD_PARTS:BOOL=(ON|1|TRUE)$' "$build/CMakeCache.txt" \
    || fail "the build ${build} does not have COPPERLINE_BOARD_PARTS=ON"
  [[ -s "$commands" ]] || fail "configure with -DCMAKE_EXPORT_COMPILE_COMMANDS=ON"
  for source in $(list sources); do
    grep -Fq "/${source}\"" "$commands" || fail "the build does not have ${source}"
  done
}

require_cases() {
  mkdir -p "$out"
  rm -f -- "$out/junit-check.json"
  cmake "-DJUNIT=$1" -DPLATFORM=posix -DPARTS_ONLY=ON \
    "-DRESULT=$out/junit-check.json" -P "$root/.github/checks/check-junit.cmake"
}

case "$1" in
  not-run)
    normal_log="$2"
    test_logs=("${@:3}")
    [[ ${#test_logs[@]} -gt 0 ]] || fail "the test logs are required"
    for log in "$normal_log" "${test_logs[@]}"; do
      [[ -s "$log" ]] || fail "missing or empty log: ${log}"
    done
    sources="$(list sources)"
    cases="$(list cases)"
    [[ -n "$sources" && -n "$cases" ]] || fail "no part has sources and tests"
    count() { grep -c . || true; }
    notice="Board parts NOT BUILT and NOT TESTED: $(count <<< "$sources") sources"
    notice="${notice}, $(count <<< "$cases") tests, $(list fuzz-modes | count) fuzz modes"
    grep -Fq -- "-- ${notice} (" "$normal_log" \
      || fail "the build log does not have '${notice}'"
    for source in $sources; do
      if grep -Fq "$source" "$normal_log"; then
        fail "the build log has the source ${source}, but the parts are left out"
      fi
    done
    for name in $cases; do
      if grep -Eq "Test[[:space:]]+#[0-9]+:[[:space:]]+${name}[[:space:]]" "${test_logs[@]}"; then
        fail "a test log has the case ${name}, but the parts are left out"
      fi
    done
    echo "c-cpp local: ${notice}. A separate step must build and test them."
    ;;
  run)
    build="$2"
    require_build "$build"
    mkdir -p "$out"
    rm -f -- "$out/junit.xml"
    level="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)"
    ctest --test-dir "$build" --label-regex '^board$' --parallel "$level" \
      --no-tests=error --output-on-failure --output-junit "$out/junit.xml"
    require_cases "$out/junit.xml"
    ;;
  check)
    [[ $# -eq 3 ]] || fail "usage: parts.sh check <build-directory> <junit-report>"
    require_build "$2"
    require_cases "$3"
    ;;
  hosted)
    engine="$2"
    scripts="$(list hosted)"
    [[ -n "$scripts" ]] || fail "no part has a hosted script"
    for script in $scripts; do
      echo "== ${script}"
      bash "$root/$script" "$engine"
    done
    ;;
  *)
    fail "unknown mode: $1"
    ;;
esac
