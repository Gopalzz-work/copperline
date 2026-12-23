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
  git ls-files -z --cached --others --exclude-standard | tar --null -T - -cf -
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
default_dir="$out_root/default"
mkdir -p "$default_dir/crashes" "$default_dir/hangs"
if [[ "$mode" == "abort" ]]; then
  echo "PROGRAM ABORT : simulated fuzzer abort"
  exit 1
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
      FUZZ_TEST_PATTERN_FILE="$state_root/core_pattern" \
      FUZZ_TEST_SUDO_LOG="$state_root/sudo.log" \
      COPPERLINE_CORE_PATTERN_FILE="$state_root/core_pattern" \
      "$@" \
      bash .github/checks/engine-fuzz.sh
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
grep -Fq '"modes_completed":34' "$case_root/evidence/fuzz/result.json" ||
  fail "hosted fuzz result did not complete 34 modes"
parts_count="$(cmake -DLIST=fuzz-modes -P "$repo_root/.github/checks/parts.cmake" | wc -l | tr -d '[:space:]')"
grep -Fq "\"parts_modes_completed\":${parts_count}," "$case_root/evidence/fuzz/result.json" ||
  fail "hosted fuzz result did not complete ${parts_count} modes of engine/parts"
for mode in $(cmake -DLIST=fuzz-modes -P "$repo_root/.github/checks/parts.cmake"); do
  grep -Fq "{\"mode\":\"${mode}\"," "$case_root/evidence/fuzz/result.json" ||
    fail "hosted fuzz result does not have the mode ${mode}"
done
printf 'PASS engine fuzz hosted prerequisite sets core_pattern and clears bypass\n'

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

# 4. Crash detection remains real: nonzero fuzzer exit, saved crash file and
# nonzero saved_crashes stats must all fail the run.
for afl_mode in abort crash_file crash_stat; do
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
    abort)
      grep -Fq "afl-fuzz failed" "$state_root/run.log" ||
        fail "abort failure message missing: $(tail -n 10 "$state_root/run.log")"
      ;;
    crash_file)
      grep -Fq "saved crash or hang" "$state_root/run.log" ||
        fail "crash file failure message missing: $(tail -n 10 "$state_root/run.log")"
      ;;
    crash_stat)
      grep -Fq "do not prove a bounded zero-crash run" "$state_root/run.log" ||
        fail "crash stat failure message missing: $(tail -n 10 "$state_root/run.log")"
      ;;
  esac
  printf 'PASS engine fuzz crash detection remains real: %s\n' "$afl_mode"
done

echo "PASS engine fuzz properties: ${tmp_root}"
