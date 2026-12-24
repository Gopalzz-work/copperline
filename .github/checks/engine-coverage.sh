#!/usr/bin/env bash
# Measure owned engine source coverage on a supported host and enforce the
# reviewed line and branch thresholds from engine/coverage-baseline.json.
# Missing/zero measurements, empty test runs and missing thresholds fail closed.
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
out="$repo_root/evidence/coverage"
build="$repo_root/build/coverage"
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
{
  echo "revision=${revision}"
  echo "tree=${tree}"
  echo "clang=$(clang --version 2>&1 | head -n 1)"
  echo "llvm-profdata=$(llvm-profdata --version 2>&1 | head -n 1)"
  echo "llvm-cov=$(llvm-cov --version 2>&1 | head -n 1)"
} | tee -a "$log"

run_logged cmake -S . -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER=clang \
  "-DCMAKE_C_FLAGS=-fprofile-instr-generate -fcoverage-mapping" \
  "-DCMAKE_EXE_LINKER_FLAGS=-fprofile-instr-generate" \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF
run_logged cmake --build "$build"

junit="$out/junit.xml"
export LLVM_PROFILE_FILE="$out/profraw-%m-%p.profraw"
rm -f "$out"/profraw-*.profraw
set +e
ctest --test-dir "$build" --no-tests=error --output-on-failure \
  --output-junit "$junit" 2>&1 | tee -a "$log"
ctest_rc=${PIPESTATUS[0]}
set -e
if [[ "$ctest_rc" -ne 0 ]]; then
  fail "CTest failed (${ctest_rc}); see ${log}"
fi
run_logged cmake -DJUNIT="$junit" -DPLATFORM=posix -DSYNTHETIC_ONLY=ON \
  "-DRESULT=$out/junit-check.json" -P .github/checks/check-junit.cmake

profraws=()
while IFS= read -r profraw; do
  profraws+=("$profraw")
done < <(find "$out" -maxdepth 1 -type f -name 'profraw-*.profraw' -size +0c | sort)
if [[ ${#profraws[@]} -eq 0 ]]; then
  fail "no non-empty coverage profile data was produced"
fi
printf 'profile files: %s\n' "${#profraws[@]}" | tee -a "$log"
rm -f -- "$out/coverage.profdata" "$out/coverage.json"
# The names are in a file, because a command line has at most 2 MiB. The tests make
# more than 17,000 profiles.
printf '%s\n' "${profraws[@]}" > "$out/profile-files.txt"
run_logged llvm-profdata merge -sparse "--input-files=$out/profile-files.txt" -o "$out/coverage.profdata"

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
