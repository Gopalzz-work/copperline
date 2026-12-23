#!/usr/bin/env bash
# Test the Node.js part of the router comparison (#69) without a router. It needs
# no npm package and no network.
# Usage: router-trial.sh [<copperline-executable>], which it does not use.
set -euo pipefail

minimum_tests=12
repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
out="$repo_root/evidence/parts/router-trial"
rm -rf -- "$out"
mkdir -p "$out"

fail() {
  echo "router trial failure: $*" >&2
  exit 1
}
command -v node >/dev/null 2>&1 || fail "node is missing"

tap="$out/tests.tap"
if ! (cd "$repo_root/adapters/router-trial" &&
    node --test --test-reporter=tap test/*.test.mjs) > "$tap" 2>&1; then
  cat "$tap" >&2
  fail "a test failed"
fi
count() {
  sed -n "s/^# $1 \([0-9][0-9]*\)\$/\1/p" "$tap"
}
[[ "$(count tests)" -ge "$minimum_tests" ]] ||
  fail "only $(count tests) tests ran, not $minimum_tests"
[[ "$(count pass)" -eq "$(count tests)" ]] || fail "a test did not pass"
echo "PASS router trial: $(count pass) tests"
