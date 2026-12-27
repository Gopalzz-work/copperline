#!/usr/bin/env bash
# Bounded pull-request parser fuzzing for the owned C11 engine with AFL++ and
# ASan. Every parser mode replays the saved corpus first and requires a bounded
# run with executions and no crashes or hangs. Logs and stats are retained.
# Usage: engine-fuzz.sh [--part <k>/<n>]
# Without a part, all modes run. Part <k>/<n> has the mode number k and then each
# n-th mode, so each mode is in one part only, also a new mode. The hosted jobs run
# one part each. The time of each mode is always 30 seconds.
# Optional environment for tests:
#   COPPERLINE_CORE_PATTERN_FILE=<path>  Read and update a fake core pattern file.
set -euo pipefail

part=1
parts_total=1
if [[ $# -ne 0 ]]; then
  if [[ $# -ne 2 || "$1" != "--part" || ! "$2" =~ ^([1-9][0-9]?)/([1-9][0-9]?)$ ]] ||
     [[ "${BASH_REMATCH[1]}" -gt "${BASH_REMATCH[2]}" ]]; then
    echo "usage: engine-fuzz.sh [--part <k>/<n>]" >&2
    exit 2
  fi
  part="${BASH_REMATCH[1]}"
  parts_total="${BASH_REMATCH[2]}"
fi

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
out="$repo_root/evidence/fuzz"
build="$repo_root/build/fuzz"
fuzz_root="$repo_root/fuzz/engine"
rm -rf -- "$out" "$build" "$fuzz_root"
mkdir -p "$out"
log="$out/fuzz.log"
: > "$log"

fail() {
  echo "engine fuzz failure: $*" | tee -a "$log" >&2
  exit 1
}

if ! bash "$repo_root/.github/checks/revision-guard.sh" "$repo_root" \
    "${CANDIDATE_REVISION:-}" "$log"; then
  exit 1
fi
revision="$(git rev-parse HEAD)"
tree="$(git rev-parse "HEAD^{tree}")"
for tool in afl-clang-fast afl-fuzz; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    fail "required fuzz tool is missing: ${tool}"
  fi
done

# AFL++ refuses a pipe core_pattern because crashes would be handled outside
# waitpid(). Mirror the existing hosted fuzz job: set core on a disposable
# GitHub-hosted runner and verify the readback. Never change a local host or
# disable AFL++ crash detection.
core_pattern_file="${COPPERLINE_CORE_PATTERN_FILE:-/proc/sys/kernel/core_pattern}"
ensure_crash_reporting() {
  if [[ ! -r "$core_pattern_file" ]]; then
    fail "cannot read crash reporting setting: ${core_pattern_file}"
  fi
  local pattern
  pattern="$(tr -d '\r\n' < "$core_pattern_file")"
  if [[ "$pattern" == "|"* ]]; then
    if [[ "${GITHUB_ACTIONS:-}" != "true" \
       || "${RUNNER_ENVIRONMENT:-}" != "github-hosted" ]]; then
      fail "core_pattern sends crashes to a pipe (${pattern}); refusing to change host configuration or disable crash detection outside a disposable GitHub-hosted runner"
    fi
    command -v sudo >/dev/null 2>&1 ||
      fail "sudo is required to set kernel.core_pattern=core on the hosted runner"
    echo "core_pattern_before=${pattern}" | tee -a "$log"
    if ! sudo sysctl -w kernel.core_pattern=core 2>&1 | tee -a "$log"; then
      fail "could not set kernel.core_pattern=core on the hosted runner; crash detection would be unreliable"
    fi
    pattern="$(tr -d '\r\n' < "$core_pattern_file")"
    if [[ "$pattern" != "core" ]]; then
      fail "kernel.core_pattern readback is '${pattern}', expected 'core'; crash detection would be unreliable"
    fi
  fi
  if [[ -z "$pattern" ]]; then
    fail "crash reporting setting is empty: ${core_pattern_file}"
  fi
  echo "core_pattern=${pattern}" | tee -a "$log"
}
ensure_crash_reporting
# Keep AFL++ crash detection enabled even if the caller exported the bypass.
unset AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES

export AFL_USE_ASAN=1
export AFL_NO_UI=1
export AFL_SKIP_CPUFREQ=1
export ASAN_OPTIONS="abort_on_error=1:detect_leaks=0:symbolize=0"

run_logged() {
  "$@" 2>&1 | tee -a "$log"
}
{
  echo "tree=${tree}"
  echo "afl-clang-fast=$(command -v afl-clang-fast)"
  echo "afl-fuzz=$(command -v afl-fuzz)"
  afl-fuzz --version 2>&1 | head -n 1 || true
} | tee -a "$log"

run_logged cmake -S . -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_C_COMPILER=afl-clang-fast \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF
run_logged cmake --build "$build" --target copperline-fuzz-parser

modes=(
  json-project
  json-profile
  json-scan
  circuit-json
  requirements-json
  sheet
  sheet-header
  adapter
  library-sym-table
  library-fp-table
  library-symbol
  library-footprint
  part-record
  part-binding
  klib-table
  klib-symbol
  klib-footprint
  mcp-message
  stock
  reference-design
  reference-binding
  part-import
  schematic-plan
  schematic-manifest
  schematic-sheet
  relayout-sheet
  rail-model
  netlist-xml
  rules-json
  expectation
  sheet-marks
  constraint-model
  system-scenario
  system-model
  system-variables
  system-series
  circuit-bench
  spice-model
  spice-raw
  variation-study
  variation-samples
  stress-model
  sheet-merge
  review-json
  decision-json
  drawings-sheet
  drawings-facts
  handoff-json
)
# The modes of engine/parts have their own number in the result.
parts_modes="$(cmake -DLIST=fuzz-modes -P .github/checks/parts.cmake)"
for mode in $parts_modes; do modes+=("$mode"); done
modes_total="${#modes[@]}"
part_modes=()
for ((i = part - 1; i < modes_total; i += parts_total)); do part_modes+=("${modes[i]}"); done
[[ "${#part_modes[@]}" -gt 0 ]] || fail "part ${part}/${parts_total} has no fuzz mode"
modes=("${part_modes[@]}")
echo "part ${part}/${parts_total}: ${#modes[@]} of ${modes_total} modes" | tee -a "$log"
: > "$out/replay.log"
# Replay and fuzz one mode. This runs in a process of its own, so a failure ends
# only this process, and the loop below then stops the job.
fuzz_mode() {
  local mode="$1" seed_dir seed_count work_dir seed attempt fuzz_rc stats failures execs
  seed_dir="$repo_root/engine/fuzz/corpus/$mode"
  [[ -d "$seed_dir" ]] || fail "missing corpus directory: ${mode}"
  seed_count="$(find "$seed_dir" -maxdepth 1 -type f | wc -l | tr -d '[:space:]')"
  [[ "$seed_count" -gt 0 ]] || fail "empty corpus for mode: ${mode}"
  work_dir="$fuzz_root/work/$mode"
  mkdir -p "$work_dir"
  if [[ "$mode" == library-* ]]; then
    cp -R "$repo_root/fixtures/synthetic-kicad/share/kicad/." "$work_dir/"
    [[ -f "$work_dir/template/sym-lib-table" && -f "$work_dir/template/fp-lib-table" ]] ||
      fail "synthetic library share fixture is incomplete"
  fi
  while IFS= read -r seed; do
    if ! "$build/copperline-fuzz-parser" "$mode" "$work_dir" < "$seed" \
        >> "$out/replay.log" 2>&1; then
      fail "seed replay failed: mode=${mode} seed=${seed}"
    fi
  done < <(find "$seed_dir" -maxdepth 1 -type f | sort)

  # AFL++ stops if a saved input needs more than one second before the run
  # starts. All of them need some milliseconds, so this is a stop of the machine.
  # Start one time more. If an input is really slow, the second start fails too.
  for attempt in 1 2; do
    set +e
    afl-fuzz -V 30 -m none -i "$seed_dir" -o "$fuzz_root/$mode" -- \
      "$build/copperline-fuzz-parser" "$mode" "$work_dir" \
      > "$out/fuzz-${mode}.log" 2>&1
    fuzz_rc=$?
    set -e
    if [[ "$fuzz_rc" -eq 0 || "$attempt" -eq 2 ]] ||
       ! grep -Eq "Test case 'id:[^']*' results in a timeout" "$out/fuzz-${mode}.log"; then
      break
    fi
    echo "fuzz ${mode}: a saved input needed more than one second; second start" | tee -a "$log"
    cp "$out/fuzz-${mode}.log" "$out/fuzz-${mode}-first.log"
    rm -rf -- "${fuzz_root:?}/$mode"
  done
  if [[ "$fuzz_rc" -ne 0 ]]; then
    fail "afl-fuzz failed for mode ${mode} (exit ${fuzz_rc}); see ${out}/fuzz-${mode}.log"
  fi
  stats="$fuzz_root/$mode/default/fuzzer_stats"
  [[ -s "$stats" ]] || fail "missing fuzzer stats for mode ${mode}"
  cp "$stats" "$out/stats-${mode}.txt"
  failures="$(find "$fuzz_root/$mode/default/crashes" "$fuzz_root/$mode/default/hangs" -type f -print -quit)"
  [[ -z "$failures" ]] || fail "fuzzer saved crash or hang for mode ${mode}: ${failures}"
  if ! awk '$1 == "run_time" && $3 >= 30 { complete=1 }
       $1 == "execs_done" && $3 >= 100 { ran=1 }
       $1 == "saved_crashes" && $3 == "0" { safe=1 }
       $1 == "saved_hangs" && $3 == "0" { live=1 }
       END { exit !(complete && ran && safe && live) }' "$stats"; then
    fail "fuzzer stats do not prove a bounded zero-crash run for mode ${mode}: ${stats}"
  fi
  execs="$(awk '$1 == "execs_done" {print $3}' "$stats")"
  printf '{"mode":"%s","starts":%s,"seeds":%s,"execs":%s,"crashes":0,"hangs":0}' \
    "$mode" "$attempt" "$seed_count" "$execs" > "$out/mode-${mode}.json"
  printf 'fuzz %s: seeds=%s execs=%s\n' "$mode" "$seed_count" "$execs" | tee -a "$log"
}

# Three modes run at a time, because a hosted runner has four processors. One
# after the other, 48 modes need more than 24 minutes.
running=0
failed=0
for mode in "${modes[@]}"; do
  if [[ "$running" -ge 3 ]]; then
    wait -n || failed=1
    running=$((running - 1))
  fi
  [[ "$failed" -eq 0 ]] || break
  fuzz_mode "$mode" &
  running=$((running + 1))
done
while [[ "$running" -gt 0 ]]; do
  wait -n || failed=1
  running=$((running - 1))
done
[[ "$failed" -eq 0 ]] || fail "a fuzz mode failed; see the message above"
mode_json=""
completed=0
for mode in "${modes[@]}"; do
  [[ -s "$out/mode-${mode}.json" ]] || fail "no result for fuzz mode ${mode}"
  mode_json="${mode_json}${mode_json:+,}$(cat "$out/mode-${mode}.json")"
  completed=$((completed + 1))
done

[[ "$completed" -eq "${#modes[@]}" ]] || fail "not all fuzz modes completed"
parts_completed=0
for mode in "${modes[@]}"; do
  if grep -Fxq -- "$mode" <<< "$parts_modes"; then parts_completed=$((parts_completed + 1)); fi
done
completed=$((completed - parts_completed))
cat > "$out/result.json" <<EOF
{"schema":"copperline.engine-fuzz.v1","ok":true,"revision":"${revision}","tree":"${tree}","worktree":"clean","duration_seconds_per_mode":30,"part":"${part}/${parts_total}","modes_total":${modes_total},"modes_completed":${completed},"parts_modes_completed":${parts_completed},"modes":[${mode_json}],"log":"${out}/fuzz.log"}
EOF
echo "PASS engine fuzz: ${out}/result.json"
