#!/usr/bin/env bash
# Measure owned engine source coverage on a supported host and enforce the
# reviewed line and branch thresholds from engine/coverage-baseline.json.
# Missing/zero measurements, empty test runs and missing thresholds fail closed.
# Usage:
#   engine-coverage.sh
#     The complete run: all tests, the merge of the profiles and both gates.
#   engine-coverage.sh --part 1/2|2/2
#     Only the tests of one part (test-parts.cmake). The merged profile and the
#     report are in evidence/coverage-parts/1 or 2. No gate runs.
#   engine-coverage.sh --merge <directory>
#     No test runs. Require both parts in this directory, from this revision, merge
#     their profiles and apply both gates.
# The hosted jobs use the two parts, because one job needed 26 of its 35 minutes.
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
source "$repo_root/.github/checks/coverage-profiles.sh"
source "$repo_root/.github/checks/sanitizer-parts.sh"
source "$repo_root/.github/checks/compile-cache.sh"
unset CMAKE_C_COMPILER_LAUNCHER
trap 'if [[ -n "${CMAKE_C_COMPILER_LAUNCHER:-}" ]]; then compile_cache_end > /dev/null || true; fi' EXIT
out="$repo_root/evidence/coverage"
build="$repo_root/build/coverage"
kind=linux-coverage
parts=""
part=""
if [[ "${1:-}" == "--merge" ]]; then
  if [[ $# -ne 2 || ! -d "$2" ]]; then
    echo "usage: engine-coverage.sh [--part 1/2|2/2 | --merge <directory>]" >&2
    exit 2
  fi
  parts="$(cd -P "$2" && pwd -P)"
  if [[ "$parts/" == "$out/"* ]]; then
    echo "the parts cannot be in ${out}, because this run removes it" >&2
    exit 2
  fi
else
  sanitizer_part "$@"
  if [[ -n "$part" && "$part" != */2 ]]; then
    echo "the coverage has the parts 1/2 and 2/2, not $part" >&2
    exit 2
  fi
  [[ -z "$part" ]] || out="$repo_root/evidence/coverage-parts/${part%/*}"
fi
rm -rf -- "$build" "$out"
mkdir -p "$out"
log="$out/coverage.log"
: > "$log"

fail() {
  echo "engine coverage failure: $*" | tee -a "$log" >&2
  exit 1
}
run_logged() {
  "$@" 2>&1 | tee -a "$log"
}

if ! bash "$repo_root/.github/checks/revision-guard.sh" "$repo_root" \
    "${CANDIDATE_REVISION:-}" "$log"; then
  fail "revision guard rejected the checkout"
fi
revision="$(git rev-parse HEAD)"
tree="$(git rev-parse "HEAD^{tree}")"
for tool in clang llvm-profdata llvm-cov; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    fail "required coverage tool is missing: ${tool}"
  fi
done
# "sed" reads all lines. "head" can end before the tool, and pipefail then stops
# this script without a message.
clang_version="$(clang --version 2>&1 | sed -n '1s/^ *//p')" ||
  fail "clang does not give its version"
profdata_version="$(llvm-profdata --version 2>&1 | sed -n '1s/^ *//p')" ||
  fail "llvm-profdata does not give its version"
tools="${clang_version}, ${profdata_version}"
{
  echo "revision=${revision}"
  echo "tree=${tree}"
  echo "clang=$(clang --version 2>&1 | head -n 1)"
  echo "llvm-profdata=$(llvm-profdata --version 2>&1 | head -n 1)"
  echo "llvm-cov=$(llvm-cov --version 2>&1 | head -n 1)"
} | tee -a "$log"

# Four tests build the engine without the coverage flags. They share their objects. This
# build has other flags than all of them, so it does not use the cache.
if [[ -z "$parts" ]]; then
  compile_cache_start > "$out/cache.txt"
  run_logged cat "$out/cache.txt"
fi
run_logged cmake -S . -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER_LAUNCHER= \
  -DCMAKE_C_COMPILER=clang \
  "-DCMAKE_C_FLAGS=-fprofile-instr-generate -fcoverage-mapping" \
  "-DCMAKE_EXE_LINKER_FLAGS=-fprofile-instr-generate" \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF
run_logged cmake --build "$build"
junit="$out/junit.xml"
rm -f -- "$out/coverage.profdata" "$out/coverage.json"
if [[ -z "$parts" ]]; then
  run_logged coverage_self_test "$build" "$out/self-test" ||
    fail "the self-test of the coverage profiles failed"
  # The raw profiles have about 7 GB. They stay in the build directory, because
  # the merged profile has all their counts, and a reader needs only that.
  profiles="$build/profiles"
  mkdir "$profiles"
  ctest_rc=0
  LLVM_PROFILE_FILE="$profiles/profraw-%m-%p.profraw" \
    sanitizer_tests "$build" "$out" "$log" || ctest_rc=$?
  if [[ "$ctest_rc" -ne 0 ]]; then
    fail "CTest failed (${ctest_rc}); see ${log}"
  fi
  run_logged sanitizer_check "$out"
  run_logged compile_cache_end
  run_logged coverage_merge "$profiles" "$out/profile-files.txt" "$out/coverage.profdata" ||
    fail "a coverage profile is damaged or missing; see ${log}"
else
  junit="$parts"
  ctest --test-dir "$build" --show-only > "$out/all-tests.txt"
  run_logged cmake -DMODE=check "-DDIRECTORY=$parts" "-DREVISION=$revision" "-DTREE=$tree" \
    "-DTOOLS=$tools" "-DTESTS=$out/all-tests.txt" "-DRESULT=$out/parts-check.json" \
    -P .github/checks/coverage-parts.cmake ||
    fail "the parts of the coverage run are not complete; see ${log}"
  run_logged llvm-profdata merge -failure-mode=any -sparse \
    "$parts"/*/coverage.profdata -o "$out/coverage.profdata" ||
    fail "a merged profile is damaged; see ${log}"
fi
if [[ -n "$part" ]]; then
  run_logged cmake -DMODE=write "-DPART=${part%/*}" "-DDIRECTORY=$out" "-DREVISION=$revision" \
    "-DTREE=$tree" "-DTOOLS=$tools" -P .github/checks/coverage-parts.cmake
  echo "PASS engine coverage tests, part ${part}: ${out}. The gates need both parts."
  exit 0
fi

# This list is an existence check. It proves that each instrumented program was
# built. It does not select what is measured: the export below takes its coverage
# mapping from the first program, build/coverage/copperline, only. llvm-cov reads
# a second program only after -object. The merged profile holds the counts of all
# programs that CTest ran.
binaries=(
  "$build/copperline"
  "$build/copperline-unit-tests"
  "$build/copperline-posix-fault-tests"
  "$build/copperline-kicad-stub"
  "$build/copperline-discovery-probe"
  "$build/copperline-fuzz-parser"
  "$build/copperline-json-scan-tests"
  "$build/copperline-circuit-json-tests"
  "$build/copperline-circuit-inspect-tests"
  "$build/copperline-requirements-tests"
  "$build/copperline-requirements-json-tests"
  "$build/copperline-requirements-operation-tests"
  "$build/copperline-requirements-cli-tests"
  "$build/copperline-part-record-tests"
  "$build/copperline-part-library-tests"
  "$build/copperline-part-import-tests"
  "$build/copperline-mcp-tests"
  "$build/copperline-mcp-server-tests"
  "$build/copperline-stock-tests"
  "$build/copperline-reference-tests"
  "$build/copperline-schematic-tests"
  "$build/copperline-schematic-read-tests"
  "$build/copperline-schematic-random-tests"
  "$build/copperline-schematic-layout-tests"
  "$build/copperline-schematic-overview-tests"
  "$build/copperline-schematic-index-tests"
  "$build/copperline-schematic-path-tests"
  "$build/copperline-relayout-tests"
  "$build/copperline-rail-tests"
  "$build/copperline-kicad-readers-tests"
  "$build/copperline-snapshot-compare-tests"
  "$build/copperline-expectation-tests"
  "$build/copperline-pcb-tests"
  "$build/copperline-sim-result-tests"
  "$build/copperline-omc-stub"
  "$build/copperline-system-sim-tests"
  "$build/copperline-system-omc-tests"
  "$build/copperline-system-report-tests"
  "$build/copperline-spice-data-tests"
  "$build/copperline-spice-bench-tests"
  "$build/copperline-ngspice-stub"
  "$build/copperline-vary-math-tests"
  "$build/copperline-vary-study-tests"
  "$build/copperline-divider-stub"
  "$build/copperline-stress-tests"
  "$build/copperline-preview-tests"
  "$build/copperline-project-tx-tests"
  "$build/copperline-tx-fault-tests"
  "$build/copperline-eval-tests"
  "$build/copperline-upgrade-tests"
  "$build/copperline-review-tests"
  "$build/copperline-handoff-tests"
  "$build/copperline-upgrade-cli"
  "$build/copperline-decision-tests"
  "$build/copperline-decision-fault-tests"
  "$build/copperline-authority-tests"
  "$build/copperline-authority-fault-tests"
  "$build/copperline-session-tests"
  "$build/copperline-drawings-tests"
)
parts_programs="$(cmake -DLIST=programs -P .github/checks/parts.cmake)"
parts_objects=("$build/copperline")
for name in $parts_programs; do
  binaries+=("$build/$name")
  parts_objects+=(-object "$build/$name")
done
for binary in "${binaries[@]}"; do
  [[ -x "$binary" ]] || fail "instrumented executable is missing: ${binary}"
done
# The sources of engine/parts have their own thresholds in engine/coverage. The
# shared baseline and its totals are for the other sources. A source without a
# command yet is only in the test programs of its part.
llvm-cov export -summary-only -instr-profile="$out/coverage.profdata" \
  "${parts_objects[@]}" > "$out/coverage-all.json" 2>> "$log"
parts_gate="$out/parts-gate.json"
parts_filter="$out/parts-filter.txt"
rm -f -- "$parts_gate" "$parts_filter"
run_logged cmake "-DCOVERAGE_JSON=$out/coverage-all.json" \
  "-DRESULT=$parts_gate" "-DFILTER=$parts_filter" \
  -P .github/checks/parts-coverage-gate.cmake
grep -Fq '"ok":true' "$parts_gate" || fail "parts coverage result is not ok: ${parts_gate}"
llvm-cov export -summary-only -instr-profile="$out/coverage.profdata" \
  -ignore-filename-regex="$(cat "$parts_filter")" \
  "${binaries[@]}" > "$out/coverage.json" 2>> "$log"
if [[ ! -s "$out/coverage.json" ]]; then
  fail "llvm-cov produced no coverage export"
fi
gate="$out/gate.json"
rm -f -- "$gate"
reference_args=()
if [[ -n "${COVERAGE_REFERENCE_EXPORT:-}" || -n "${COVERAGE_REFERENCE_LOG:-}" ]]; then
  if [[ -z "${COVERAGE_REFERENCE_EXPORT:-}" || -z "${COVERAGE_REFERENCE_LOG:-}" ]]; then
    fail "COVERAGE_REFERENCE_EXPORT and COVERAGE_REFERENCE_LOG must be set together"
  fi
  reference_args+=("-DREFERENCE_EXPORT=$COVERAGE_REFERENCE_EXPORT" "-DREFERENCE_LOG=$COVERAGE_REFERENCE_LOG")
fi
set +e
cmake "-DCOVERAGE_JSON=$out/coverage.json" \
  "-DTHRESHOLDS=$repo_root/engine/coverage-baseline.json" \
  "-DSOURCE_ROOT=$repo_root" \
  "${reference_args[@]}" \
  "-DRESULT=$gate" -P .github/checks/coverage-gate.cmake 2>&1 | tee -a "$log"
gate_rc=${PIPESTATUS[0]}
set -e
if [[ "$gate_rc" -ne 0 ]]; then
  fail "coverage gate rejected the measurement (${gate_rc}); see ${gate}"
fi
[[ -s "$gate" ]] || fail "coverage gate did not write its result: ${gate}"
if ! grep -Fq '"ok":true' "$gate"; then
  fail "coverage gate result is not ok: ${gate}"
fi
cat > "$out/result.json" <<EOF
{"schema":"copperline.coverage-run.v1","ok":true,"revision":"${revision}","tree":"${tree}","worktree":"clean","coverage_export":"${out}/coverage.json","gate":"${gate}","junit":"${junit}","log":"${log}"}
EOF
echo "PASS engine coverage: ${gate}"
