#!/usr/bin/env bash
# Check the tests of engine/parts apart from the other tests.
# Usage:
#   parts.sh not-run <normal-log> <test-log>...
#     The local verifier leaves these tests out. Confirm that its build has their
#     sources, that its output says NOT RUN with their number, and that no test
#     log has one of them.
#   parts.sh run <build-directory>
#     Run only these tests and require every case.
#   parts.sh hosted <copperline-executable>
#     Run the hosted scripts, such as board-demos.sh.
set -euo pipefail

root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
out="$root/evidence/parts"

fail() {
  echo "engine parts failure: $*" >&2
  exit 1
}
[[ $# -ge 2 ]] || fail "usage: parts.sh not-run|run|hosted <path>..."
list() { cmake "-DLIST=$1" -P "$root/.github/checks/parts.cmake" | tr -d '\r'; }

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
    for source in $sources; do
      grep -Fq "$source" "$normal_log" \
        || fail "the build log does not have the source ${source}"
    done
    count="$(printf '%s\n' "$cases" | wc -l | tr -d '[:space:]')"
    notice="NOT RUN: ${count} board tests"
    grep -Fq -- "$notice" "$normal_log" \
      || fail "the build log does not have '${notice}'"
    for name in $cases; do
      if grep -Eq "Test[[:space:]]+#[0-9]+:[[:space:]]+${name}[[:space:]]" "${test_logs[@]}"; then
        fail "a test log has the case ${name}, but its tests are left out"
      fi
    done
    echo "c-cpp local: ${notice}. A separate step must run them."
    ;;
  run)
    build="$2"
    mkdir -p "$out"
    rm -f -- "$out/junit.xml" "$out/junit-check.json"
    level="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)"
    ctest --test-dir "$build" --label-regex '^board$' --parallel "$level" \
      --no-tests=error --output-on-failure --output-junit "$out/junit.xml"
    cmake "-DJUNIT=$out/junit.xml" -DPLATFORM=posix -DPARTS_ONLY=ON \
      "-DRESULT=$out/junit-check.json" -P "$root/.github/checks/check-junit.cmake"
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
