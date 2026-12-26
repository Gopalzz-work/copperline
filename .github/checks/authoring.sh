#!/usr/bin/env bash
# Test the optional tscircuit adapter with real isolation and an installed CLI.
# Install the pinned packages first, as a separate step:
#   npm ci --ignore-scripts --prefix adapters/tscircuit
# Run as a normal user. Each missing prerequisite is a failure, not a skip.
set -euo pipefail

minimum_tests=435
repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
out="$repo_root/evidence/authoring"
build="$repo_root/build/authoring"
rm -rf -- "$build" "$out"
mkdir -p "$out"
log="$out/authoring.log"
: > "$log"

fail() {
  echo "authoring: $1" | tee -a "$log" >&2
  exit 1
}

run_logged() {
  "$@" 2>&1 | tee -a "$log"
}

bash .github/checks/revision-guard.sh "$repo_root" \
  "${CANDIDATE_REVISION:-}" "$log" || exit 1

# Use the Node.js of the host, or a later one from the runner tool cache.
node_ok() {
  "$1" -e 'const [a, b] = process.versions.node.split(".").map(Number);
    process.exit(a >= 24 || (a === 22 && b >= 13) ? 0 : 1)' 2>/dev/null
}
node=""
for candidate in "$(command -v node || true)" \
    "${RUNNER_TOOL_CACHE:-/opt/hostedtoolcache}"/node/{22,24}.*/x64/bin/node; do
  if [[ -x "$candidate" ]] && node_ok "$candidate"; then
    node="$candidate"
    break
  fi
done
[[ -n "$node" ]] || fail "Node.js 22.13 or later in version 22, or 24, is missing"
echo "node: $node $("$node" --version)" | tee -a "$log"

run_logged cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF
run_logged cmake --build "$build" --target copperline
run_logged cmake --install "$build" --prefix "$build/installed"
exe="$build/installed/bin/copperline"
[[ -x "$exe" ]] || fail "the installed copperline is missing"

# Ubuntu 24.04 lets AppArmor forbid unprivileged user namespaces. Prove that
# the adapter refuses to run then. After that, permit them on this runner.
# The hosted job must give this proof. Another host can have no restriction.
knob=/proc/sys/kernel/apparmor_restrict_unprivileged_userns
if [[ -r "$knob" && "$(cat "$knob")" == 1 ]]; then
  status=0
  "$node" adapters/tscircuit/adapter.mjs build \
    --design adapters/tscircuit/test/designs/dual-follower.tsx \
    --out "$out/refused" > "$out/refusal.json" || status=$?
  cat "$out/refusal.json" >> "$log"
  [[ "$status" -eq 7 && ! -e "$out/refused" ]] ||
    fail "the adapter did not refuse a host without isolation: $status"
  grep -q '"reason":"isolation_unavailable"' "$out/refusal.json" ||
    fail "the refusal has another reason"
  echo "PASS refusal under the AppArmor restriction" | tee -a "$log"
  run_logged sudo -n sysctl -w kernel.apparmor_restrict_unprivileged_userns=0
elif [[ "${GITHUB_ACTIONS:-}" == true ]]; then
  fail "the AppArmor restriction is not active, so the refusal is not proved"
else
  echo "NOT RUN refusal under the AppArmor restriction: not active" |
    tee -a "$log"
fi

tap="$out/tests.tap"
status=0
# Each file is independent. Four at once also on a host with fewer processors. A
# hosted runner has four. With three, the tests needed 314 seconds, and the longest
# file needed 218 (run 51890938850).
(cd adapters/tscircuit && COPPERLINE_EXE="$exe" "$node" --test \
  --test-concurrency=4 --test-reporter=tap test/*.test.mjs) > "$tap" 2>&1 ||
  status=$?
grep -E '^(ok|not ok|# (tests|pass|fail|cancelled|skipped|todo))' "$tap" |
  tee -a "$log"
if [[ "$status" -ne 0 ]]; then
  cat "$tap" >&2
  fail "the adapter tests failed with status $status"
fi
count() {
  sed -n "s/^# $1 \([0-9][0-9]*\)\$/\1/p" "$tap"
}
[[ "$(count tests)" -ge "$minimum_tests" ]] ||
  fail "only $(count tests) tests ran, not $minimum_tests"
[[ "$(count pass)" -eq "$(count tests)" ]] || fail "a test did not pass"
echo "PASS authoring: $(count pass) tests" | tee -a "$log"
