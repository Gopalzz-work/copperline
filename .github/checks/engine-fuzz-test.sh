#!/usr/bin/env bash
# Regression properties for the hosted engine fuzz prerequisite and crash
# detection. Uses stub sudo and AFL++ tools with a private fake core_pattern
# file so host configuration is never changed and no AFL++ install is needed.
set -euo pipefail

script_dir="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -P "$script_dir/../.." && pwd)"
tmp_root="$(mktemp -d)"
cleanup() { rm -rf -- "$tmp_root"; }
trap cleanup EXIT

fail() {
  printf 'FAIL engine fuzz property: %s\n' "$*" >&2
  exit 1
}

for tool in git cmake ninja; do
  command -v "$tool" >/dev/null 2>&1 || fail "required test tool is missing: ${tool}"
done
real_cc="$(command -v clang || command -v cc || true)"
[[ -n "$real_cc" ]] || fail "required test C compiler is missing"

# Disposable clean repository copy including current non-ignored inputs.
base="$tmp_root/base"
mkdir -p "$base"
(
  cd "$repo_root"
  # "S" is a file that reuse.mjs removed, because it is no input.
  git ls-files -z -t --cached --others --exclude-standard | sed -z '/^S /d; s/^. //' | tar --null -T - -cf -
) | tar -xf - -C "$base"
git -C "$base" init -q
git -C "$base" add -A
git -C "$base" -c user.name="Copperline Property" \
  -c user.email="copperline-property@example.invalid" \
  -c commit.gpgsign=false commit -qm "engine fuzz fixture"
revision="$(git -C "$base" rev-parse HEAD)"
[[ -n "$revision" ]] || fail "fixture revision is empty"

stub_bin="$tmp_root/stub-bin"
mkdir -p "$stub_bin"

# The first case builds the fuzz program from the sources. All cases have the same
# sources and the same compiler, so the other cases use a copy of this program. One
# build for each case needed 3.5 minutes (run 51890938850).
cat > "$stub_bin/cmake" <<'STUB'
#!/usr/bin/env bash
set -euo pipefail
if [[ -s "$FUZZ_TEST_PROGRAM" ]]; then
  if [[ "$*" == "-S . -B "* ]]; then
    exit 0
  elif [[ "$1" == "--build" ]]; then
    mkdir -p "$2"
    cp "$FUZZ_TEST_PROGRAM" "$2/copperline-fuzz-parser"
    exit 0
  fi
fi
exec "$FUZZ_TEST_REAL_CMAKE" "$@"
STUB
chmod +x "$stub_bin/cmake"
program="$tmp_root/copperline-fuzz-parser"
real_cmake="$(command -v cmake)"

cat > "$stub_bin/afl-clang-fast" <<'STUB'
#!/usr/bin/env bash
set -euo pipefail
exec "$FUZZ_TEST_REAL_CC" "$@"
STUB
chmod +x "$stub_bin/afl-clang-fast"

cat > "$stub_bin/sudo" <<'STUB'
#!/usr/bin/env bash
set -euo pipefail
printf '%s\n' "$*" >> "$FUZZ_TEST_SUDO_LOG"
mode="${FUZZ_TEST_SUDO_MODE:-write}"
if [[ "$mode" == "fail" ]]; then
  echo "sudo: simulated sysctl failure" >&2
  exit 1
fi
if [[ "$mode" == "write" ]]; then
  case "$*" in
    *kernel.core_pattern=core*)
      printf 'core\n' > "$FUZZ_TEST_PATTERN_FILE"
      ;;
  esac
fi
exit 0
STUB
chmod +x "$stub_bin/sudo"

cat > "$stub_bin/afl-fuzz" <<'STUB'
#!/usr/bin/env bash
set -euo pipefail
pattern_file="${FUZZ_TEST_PATTERN_FILE:-/proc/sys/kernel/core_pattern}"
pattern="$(tr -d '\r\n' < "$pattern_file")"
if [[ "$pattern" == "|"* ]]; then
  echo "PROGRAM ABORT : Pipe at the beginning of 'core_pattern'"
  exit 1
fi
if [[ -n "${AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES+x}" ]]; then
  echo "PROGRAM ABORT : crash detection bypass variable is set"
  exit 1
fi
mode="${FUZZ_TEST_AFL_MODE:-ok}"
out_root=""
while [[ $# -gt 0 ]]; do
  case "$1" in
    -o)
      out_root="$2"
      shift 2
      ;;
    -V|-m|-i)
      shift 2
      ;;
    --)
      shift
      break
      ;;
    *)
      shift
      ;;
  esac
done
[[ -n "$out_root" ]] || { echo "stub afl-fuzz: missing -o" >&2; exit 2; }
printf '%s\n' "$(basename "$out_root")" >> "$FUZZ_TEST_STARTS"
default_dir="$out_root/default"
mkdir -p "$default_dir/crashes" "$default_dir/hangs"
if [[ "$mode" == "abort" ||
      ( "$mode" == last_abort && "$out_root" == */decision-json ) ]]; then
  echo "PROGRAM ABORT : simulated fuzzer abort"
  exit 1
fi
if [[ "$mode" == dry_crash ]]; then
  echo "PROGRAM ABORT : Test case 'id:000000,time:0,execs:0,orig:a.txt' results in a crash"
  exit 1
fi
# A saved input that is slow in the first start only, or in each start.
if [[ "$mode" == slow_* && "$out_root" == */library-sym-table ]]; then
  if [[ "$mode" == slow_always || "$(grep -Fxc library-sym-table "$FUZZ_TEST_STARTS")" -eq 1 ]]; then
    printf '[-] PROGRAM ABORT : \033[0mTest case %s results in a timeout\n' \
      "'id:000000,time:0,execs:0,orig:a.txt'"
    exit 1
  fi
fi
if [[ "$mode" == "no_stats" ]]; then
  exit 0
fi
saved_crashes=0
saved_hangs=0
if [[ "$mode" == "crash_stat" ]]; then saved_crashes=1; fi
if [[ "$mode" == "hang_stat" ]]; then saved_hangs=1; fi
if [[ "$mode" == "crash_file" ]]; then
  printf 'crash\n' > "$default_dir/crashes/id:000000,sig:11"
fi
if [[ "$mode" == "hang_file" ]]; then
  printf 'hang\n' > "$default_dir/hangs/id:000000,sig:11"
fi
cat > "$default_dir/fuzzer_stats" <<STATS
run_time        : 31
execs_done      : 150
saved_crashes   : ${saved_crashes}
saved_hangs     : ${saved_hangs}
STATS
exit 0
STUB
chmod +x "$stub_bin/afl-fuzz"

fuzz_arguments=()
invoke_fuzz() {
  local label="$1"
  shift
  local case_root="$tmp_root/case-${label}"
  local state_root="$tmp_root/state-${label}"
  rm -rf -- "$case_root" "$state_root"
  cp -a -- "$base" "$case_root"
  mkdir -p "$state_root"
  printf '|/usr/share/apport/apport %%p %%c %%P %%g %%s %%t %%h -- %%E\n' \
    > "$state_root/core_pattern"
  (
    cd "$case_root"
    env -u GITHUB_ACTIONS -u RUNNER_ENVIRONMENT \
      -u AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES \
      PATH="$stub_bin:$PATH" \
      CANDIDATE_REVISION="$revision" \
      FUZZ_TEST_REAL_CC="$real_cc" \
      FUZZ_TEST_REAL_CMAKE="$real_cmake" \
      FUZZ_TEST_PROGRAM="$program" \
      FUZZ_TEST_PATTERN_FILE="$state_root/core_pattern" \
      FUZZ_TEST_SUDO_LOG="$state_root/sudo.log" \
      FUZZ_TEST_STARTS="$state_root/starts" \
      COPPERLINE_CORE_PATTERN_FILE="$state_root/core_pattern" \
      "$@" \
      bash .github/checks/engine-fuzz.sh ${fuzz_arguments[@]+"${fuzz_arguments[@]}"}
  ) > "$state_root/run.log" 2>&1
}

# 1. Hosted-like runner with pipe core_pattern: prerequisite sets core, clears
# any AFL bypass variable, completes all modes and records evidence.
set +e
invoke_fuzz hosted-ok GITHUB_ACTIONS=true RUNNER_ENVIRONMENT=github-hosted \
  FUZZ_TEST_SUDO_MODE=write FUZZ_TEST_AFL_MODE=ok \
  AFL_I_DONT_CARE_ABOUT_MISSING_CRASHES=1
rc=$?
set -e
state_root="$tmp_root/state-hosted-ok"
case_root="$tmp_root/case-hosted-ok"
[[ "$rc" -eq 0 ]] || fail "hosted pipe core_pattern run failed (exit ${rc}): $(tail -n 20 "$state_root/run.log")"
grep -Fq "core_pattern=core" "$state_root/run.log" ||
  fail "hosted run did not record core_pattern=core"
grep -Fq "sysctl -w kernel.core_pattern=core" "$state_root/sudo.log" ||
  fail "hosted run did not request kernel.core_pattern=core: $(cat "$state_root/sudo.log" 2>/dev/null || true)"
[[ "$(tr -d '\r\n' < "$state_root/core_pattern")" == "core" ]] ||
  fail "hosted prerequisite did not set the fake core_pattern to core"
[[ -s "$case_root/evidence/fuzz/result.json" ]] ||
  fail "hosted success did not write fuzz result evidence"
grep -Fq '"ok":true' "$case_root/evidence/fuzz/result.json" ||
  fail "hosted fuzz result is not ok"
grep -Fq '"modes_completed":48' "$case_root/evidence/fuzz/result.json" ||
  fail "hosted fuzz result did not complete 48 modes"
parts_count="$(cmake -DLIST=fuzz-modes -P "$repo_root/.github/checks/parts.cmake" | wc -l | tr -d '[:space:]')"
grep -Fq "\"parts_modes_completed\":${parts_count}," "$case_root/evidence/fuzz/result.json" ||
  fail "hosted fuzz result did not complete ${parts_count} modes of engine/parts"
for mode in $(cmake -DLIST=fuzz-modes -P "$repo_root/.github/checks/parts.cmake"); do
  grep -Fq "{\"mode\":\"${mode}\"," "$case_root/evidence/fuzz/result.json" ||
    fail "hosted fuzz result does not have the mode ${mode}"
done
printf 'PASS engine fuzz hosted prerequisite sets core_pattern and clears bypass\n'
cp "$case_root/build/fuzz/copperline-fuzz-parser" "$program"
sort "$state_root/starts" > "$tmp_root/all-modes"

# 2. Pipe core_pattern outside a disposable GitHub-hosted runner must fail
# closed without invoking sudo, changing the file or starting the fuzzer.
set +e
invoke_fuzz nonhosted-refused FUZZ_TEST_SUDO_MODE=write FUZZ_TEST_AFL_MODE=ok
rc=$?
set -e
state_root="$tmp_root/state-nonhosted-refused"
case_root="$tmp_root/case-nonhosted-refused"
[[ "$rc" -ne 0 ]] || fail "non-hosted pipe core_pattern was accepted"
grep -Fiq "refusing" "$state_root/run.log" ||
  fail "non-hosted refusal message missing: $(tail -n 10 "$state_root/run.log")"
[[ ! -e "$state_root/sudo.log" ]] ||
  fail "non-hosted run invoked sudo: $(cat "$state_root/sudo.log")"
[[ "$(head -c 1 "$state_root/core_pattern")" == "|" ]] ||
  fail "non-hosted run changed the core_pattern file"
[[ ! -e "$case_root/evidence/fuzz/fuzz-json-project.log" ]] ||
  fail "non-hosted run started afl-fuzz"
[[ ! -e "$case_root/evidence/fuzz/result.json" ]] ||
  fail "non-hosted run wrote result evidence"
printf 'PASS engine fuzz refuses pipe core_pattern outside hosted runner\n'

# 3. A failing sysctl or a no-op readback must still fail closed.
for sudo_mode in fail noop; do
  set +e
  invoke_fuzz "sudo-${sudo_mode}" GITHUB_ACTIONS=true \
    RUNNER_ENVIRONMENT=github-hosted \
    FUZZ_TEST_SUDO_MODE="$sudo_mode" FUZZ_TEST_AFL_MODE=ok
  rc=$?
  set -e
  state_root="$tmp_root/state-sudo-${sudo_mode}"
  case_root="$tmp_root/case-sudo-${sudo_mode}"
  [[ "$rc" -ne 0 ]] || fail "sudo mode ${sudo_mode} was accepted"
  grep -Fiq "core_pattern" "$state_root/run.log" ||
    fail "sudo mode ${sudo_mode} missing core_pattern failure: $(tail -n 10 "$state_root/run.log")"
  [[ "$(head -c 1 "$state_root/core_pattern")" == "|" ]] ||
    fail "sudo mode ${sudo_mode} changed fake core_pattern unexpectedly"
  [[ ! -e "$case_root/evidence/fuzz/result.json" ]] ||
    fail "sudo mode ${sudo_mode} wrote result evidence"
  printf 'PASS engine fuzz rejected core_pattern prerequisite failure: %s\n' "$sudo_mode"
done

# 4. Crash detection remains real: nonzero fuzzer exit, a crash or hang file and
# nonzero saved_crashes or saved_hangs stats must all fail the run. Only an input
# that is too slow gives a second start.
for afl_mode in abort last_abort dry_crash slow_always crash_file crash_stat hang_file \
    hang_stat no_stats; do
  set +e
  invoke_fuzz "detect-${afl_mode}" GITHUB_ACTIONS=true \
    RUNNER_ENVIRONMENT=github-hosted \
    FUZZ_TEST_SUDO_MODE=write FUZZ_TEST_AFL_MODE="$afl_mode"
  rc=$?
  set -e
  state_root="$tmp_root/state-detect-${afl_mode}"
  case_root="$tmp_root/case-detect-${afl_mode}"
  [[ "$rc" -ne 0 ]] || fail "crash condition ${afl_mode} was accepted"
  [[ ! -e "$case_root/evidence/fuzz/result.json" ]] ||
    fail "crash condition ${afl_mode} wrote result evidence"
  case "$afl_mode" in
    abort|last_abort|dry_crash|slow_always)
      grep -Fq "afl-fuzz failed" "$state_root/run.log" ||
        fail "abort failure message missing: $(tail -n 10 "$state_root/run.log")"
      ;;
    crash_file|hang_file)
      grep -Fq "saved crash or hang" "$state_root/run.log" ||
        fail "crash file failure message missing: $(tail -n 10 "$state_root/run.log")"
      ;;
    no_stats)
      grep -Fq "missing fuzzer stats" "$state_root/run.log" ||
        fail "missing stats message missing: $(tail -n 10 "$state_root/run.log")"
      ;;
    crash_stat|hang_stat)
      grep -Fq "do not prove a bounded zero-crash run" "$state_root/run.log" ||
        fail "crash stat failure message missing: $(tail -n 10 "$state_root/run.log")"
      ;;
  esac
  expected_twice=""
  [[ "$afl_mode" != slow_always ]] || expected_twice="      2 library-sym-table"
  twice="$(sort "$state_root/starts" | uniq -c | awk '$1 != 1 { printf "%7d %s\n", $1, $2 }')"
  [[ "$twice" == "$expected_twice" ]] ||
    fail "crash condition ${afl_mode} has a wrong number of starts: ${twice}"
  printf 'PASS engine fuzz crash detection remains real: %s\n' "$afl_mode"
done

# 5. A stop of the machine before a run starts it one time more, and the result
# says so.
set +e
invoke_fuzz slow-once GITHUB_ACTIONS=true RUNNER_ENVIRONMENT=github-hosted \
  FUZZ_TEST_SUDO_MODE=write FUZZ_TEST_AFL_MODE=slow_once
rc=$?
set -e
state_root="$tmp_root/state-slow-once"
case_root="$tmp_root/case-slow-once"
[[ "$rc" -eq 0 ]] ||
  fail "one slow start failed the run (exit ${rc}): $(tail -n 10 "$state_root/run.log")"
grep -Fq "fuzz library-sym-table: a saved input needed more than one second" \
  "$state_root/run.log" || fail "the second start is not in the log"
[[ -s "$case_root/evidence/fuzz/fuzz-library-sym-table-first.log" ]] ||
  fail "the log of the first start is lost"
grep -Fq '"modes_completed":48' "$case_root/evidence/fuzz/result.json" ||
  fail "the run with a second start did not complete 48 modes"
[[ "$(grep -o '"starts":2' "$case_root/evidence/fuzz/result.json" | wc -l)" -eq 1 ]] &&
  grep -Fq '"mode":"library-sym-table","starts":2,' "$case_root/evidence/fuzz/result.json" ||
  fail "the result does not name the mode with a second start"
printf 'PASS engine fuzz starts again after one slow saved input\n'

# 6. The parts together start each mode one time. A part that does not exist, or
# that has no mode, is refused.
all="$(wc -l < "$tmp_root/all-modes" | tr -d '[:space:]')"
for total in 2 4; do
  : > "$tmp_root/part-modes"
  for ((k = 1; k <= total; k++)); do
    fuzz_arguments=(--part "$k/$total")
    invoke_fuzz "part-$k-$total" GITHUB_ACTIONS=true RUNNER_ENVIRONMENT=github-hosted \
      FUZZ_TEST_SUDO_MODE=write FUZZ_TEST_AFL_MODE=ok ||
      fail "part $k/$total failed: $(tail -n 10 "$tmp_root/state-part-$k-$total/run.log")"
    grep -Fq "\"part\":\"$k/$total\",\"modes_total\":$all," \
      "$tmp_root/case-part-$k-$total/evidence/fuzz/result.json" ||
      fail "the result of part $k/$total does not name the part and $all modes"
    cat "$tmp_root/state-part-$k-$total/starts" >> "$tmp_root/part-modes"
  done
  sort "$tmp_root/part-modes" | cmp - "$tmp_root/all-modes" ||
    fail "$total parts do not have each mode one time"
  printf 'PASS engine fuzz: %s parts have each of %s modes one time\n' "$total" "$all"
done
for wrong in 0/5 6/5 5 1/0 "$((all + 1))/$((all + 1))"; do
  fuzz_arguments=(--part "$wrong")
  if invoke_fuzz wrong-part GITHUB_ACTIONS=true RUNNER_ENVIRONMENT=github-hosted \
      FUZZ_TEST_SUDO_MODE=write FUZZ_TEST_AFL_MODE=ok; then
    fail "part $wrong was accepted"
  fi
  [[ ! -e "$tmp_root/state-wrong-part/starts" ]] || fail "part $wrong started a mode"
done
printf 'PASS engine fuzz refuses a wrong part\n'

echo "PASS engine fuzz properties: ${tmp_root}"
