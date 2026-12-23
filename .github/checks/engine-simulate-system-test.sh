#!/usr/bin/env bash
# Properties of engine-simulate-system.sh: it passes only if the three required
# tests ran, and a run that must be offline never passes with a network. Uses stub
# omc, cmake, ctest and unshare, so no OpenModelica and no privilege is needed.
set -euo pipefail

script_dir="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo_root="$(cd -P "$script_dir/../.." && pwd)"
tmp_root="$(mktemp -d)"
cleanup() { rm -rf -- "$tmp_root"; }
trap cleanup EXIT

fail() {
  printf 'FAIL simulate-system property: %s\n' "$*" >&2
  exit 1
}

command -v git >/dev/null 2>&1 || fail "required test tool is missing: git"

# A disposable clean repository with only the script and its guard.
base="$tmp_root/base"
mkdir -p "$base/.github/checks"
cp -- "$repo_root/.github/checks/engine-simulate-system.sh" \
  "$repo_root/.github/checks/revision-guard.sh" "$base/.github/checks/"
printf 'build/\nevidence/\n' > "$base/.gitignore"
git -C "$base" init -q
git -C "$base" add -A
git -C "$base" -c user.name="Copperline Property" \
  -c user.email="copperline-property@example.invalid" \
  -c commit.gpgsign=false commit -qm "simulate system fixture"
revision="$(git -C "$base" rev-parse HEAD)"
[[ -n "$revision" ]] || fail "fixture revision is empty"

stub_bin="$tmp_root/stub-bin"
mkdir -p "$stub_bin"

cat > "$stub_bin/omc" <<'STUB'
#!/usr/bin/env bash
echo "v1.28.0-stub"
STUB

cat > "$stub_bin/uname" <<'STUB'
#!/usr/bin/env bash
echo "Linux"
STUB

cat > "$stub_bin/cmake" <<'STUB'
#!/usr/bin/env bash
printf '%s\n' "$@" >> "$SIMULATE_TEST_STATE/cmake.log"
STUB

# The mode of the network: ok, denied (no namespace), or device.
cat > "$stub_bin/unshare" <<'STUB'
#!/usr/bin/env bash
set -euo pipefail
if [[ "$SIMULATE_TEST_NETWORK" == "denied" ]]; then
  echo "unshare: unshare failed: Operation not permitted" >&2
  exit 1
fi
[[ "$1" == "-n" ]] || exit 2
shift
if [[ "$1" == "--" ]]; then shift; fi
if [[ "$*" == *"cat /proc/net/dev" ]]; then
  printf 'Inter-|   Receive\n face |bytes\n    lo: 0 0\n'
  if [[ "$SIMULATE_TEST_NETWORK" == "device" ]]; then
    printf '  eth0: 0 0\n'
  fi
  exit 0
fi
SIMULATE_TEST_ISOLATED=1 exec "$@"
STUB

cat > "$stub_bin/sudo" <<'STUB'
#!/usr/bin/env bash
[[ "$1" == "-n" ]] || exit 2
shift
exec "$@"
STUB

cat > "$stub_bin/setpriv" <<'STUB'
#!/usr/bin/env bash
while [[ "$1" == --* ]]; do shift; done
exec "$@"
STUB

# The mode of the tests: ok, missing-command, missing-adapter,
# missing-record, skipped or fail.
cat > "$stub_bin/ctest" <<'STUB'
#!/usr/bin/env bash
set -euo pipefail
printf 'isolated=%s\n' "${SIMULATE_TEST_ISOLATED:-0}" \
  > "$SIMULATE_TEST_STATE/ctest.log"
junit=""
while [[ $# -gt 0 ]]; do
  if [[ "$1" == "--output-junit" ]]; then junit="$2"; fi
  shift
done
[[ -n "$junit" ]] || exit 2
adapter='	<testcase name="real_openmodelica" classname="real_openmodelica" time="1" status="run">'
command='	<testcase name="real_system_simulation" classname="real_system_simulation" time="1" status="run">'
record='	<testcase name="real_openmodelica_record" classname="real_openmodelica_record" time="1" status="run">'
other='	<testcase name="another_test" classname="real_system_simulation" time="1" status="run">'
case "$SIMULATE_TEST_TESTS" in
  missing-command) command="$other" ;;
  missing-adapter) adapter="$other" ;;
  missing-record) record="$other" ;;
  skipped) command="${command/status=\"run\"/status=\"notrun\"}" ;;
esac
printf '<testsuite>\n%s\n\t</testcase>\n%s\n\t</testcase>\n%s\n\t</testcase>\n</testsuite>\n' \
  "$record" "$adapter" "$command" > "$junit"
[[ "$SIMULATE_TEST_TESTS" != "fail" ]]
STUB
chmod +x "$stub_bin"/*

# check <label> <pass|fail> <network> <tests> <text of the log> [NAME=value...]
#   [-- argument...]
check() {
  local label="$1" expected="$2" network="$3" tests="$4" text="$5" rc=0
  shift 5
  local settings=()
  while [[ $# -gt 0 && "$1" != "--" ]]; do
    settings+=("$1")
    shift
  done
  if [[ $# -gt 0 ]]; then shift; fi
  case_root="$tmp_root/case-${label}"
  state="$tmp_root/state-${label}"
  cp -a -- "$base" "$case_root"
  mkdir -p "$state"
  env -u GITHUB_ACTIONS PATH="$stub_bin:$PATH" \
    CANDIDATE_REVISION="$revision" SIMULATE_TEST_STATE="$state" \
    SIMULATE_TEST_NETWORK="$network" SIMULATE_TEST_TESTS="$tests" \
    ${settings[@]+"${settings[@]}"} \
    bash "$case_root/.github/checks/engine-simulate-system.sh" "$@" \
    > "$state/run.log" 2>&1 || rc=$?
  result="$case_root/evidence/simulate-system/result.json"
  if [[ "$expected" == "pass" ]]; then
    [[ "$rc" -eq 0 && -s "$result" ]] ||
      fail "${label}: exit ${rc}: $(tail -n 20 "$state/run.log")"
  else
    [[ "$rc" -ne 0 ]] || fail "${label}: accepted"
    [[ ! -e "$result" ]] || fail "${label}: wrote a result"
  fi
  grep -Fq -- "$text" "$state/run.log" ||
    fail "${label}: no '${text}' in: $(tail -n 20 "$state/run.log")"
  printf 'PASS simulate-system %s\n' "$label"
}

# 1. The three tests ran in the isolated run, and the build got the omc of the
# evidence.
check hosted-ok pass ok ok "devices=lo" GITHUB_ACTIONS=true
grep -Fxq -- "-DCOPPERLINE_OMC_CLI=$stub_bin/omc" "$state/cmake.log" ||
  fail "the build did not get the path of omc: $(cat "$state/cmake.log")"
grep -Fxq "isolated=1" "$state/ctest.log" || fail "the tests had a network"
grep -Fq "\"omc\":\"$stub_bin/omc\"" "$result" || fail "no path of omc"
grep -Fq '"passed":3' "$result" || fail "no count of the tests"
grep -Fq '"offline":true' "$result" || fail "no statement of offline use"

# 2. A missing test is not a pass, also if another test ran.
for tests in missing-command missing-adapter missing-record; do
  check "$tests" fail ok "$tests" "The required test"
done
check skipped-test fail ok skipped "2 of 3 ran"
check failed-test fail ok fail "isolation="

# 3. Without a namespace, a run that must be offline stops before the tests.
check hosted-denied fail denied ok "must prove offline use" GITHUB_ACTIONS=true
[[ ! -e "$state/ctest.log" ]] || fail "hosted-denied: the tests started"
check option-denied fail denied ok "must prove offline use" -- --require-offline
check device fail device ok "has a network device" GITHUB_ACTIONS=true
check wrong-option fail ok ok "Usage:" -- --offline

# 4. A local run without the option passes and states the network.
check local-denied pass denied ok "no evidence for offline use"
grep -Fq '"offline":false' "$result" || fail "local-denied: wrong statement"

echo "PASS simulate-system properties"
