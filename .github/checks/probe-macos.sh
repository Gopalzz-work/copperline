#!/usr/bin/env bash
# TEMPORARY: measure the start of programs on macOS. Remove after the measurement.
set -uo pipefail
exe="$PWD/build/engine-Release/copperline"
sysctl -n machdep.cpu.brand_string hw.ncpu
spctl --status
/usr/sbin/DevToolsSecurity -status
place="$(mktemp -d)"
measure() {
  local label="$1" start
  shift
  start="$(perl -MTime::HiRes=time -e 'printf "%.3f", time')"
  "$@"
  perl -MTime::HiRes=time -e 'printf "MEASURE %s: %.2f s\n", $ARGV[0], time - $ARGV[1]' "$label" "$start"
}
starts() { for _ in $(seq 100); do "$exe" --version > /dev/null; done; }
cmakes() { for _ in $(seq 100); do cmake -E true; done; }
copies() { for i in $(seq 100); do cp "$exe" "$place/$1$i"; "$place/$1$i" --version > /dev/null; done; }
links() { for i in $(seq 100); do cp "$exe" "$place/$1$i"; done; }
tests() { ctest --test-dir build/engine-Release --parallel "$1" --tests-regex '^(installed_simulate_circuit|installed_tx|installed_upgrade|installed_eval_parts|installed_session|unit_coverage_gate|installed_versions_upgrade_checks)$' | grep -E 'sec$|tests passed'; }
measure "100 starts of copperline" starts
measure "100 starts of cmake" cmakes
measure "100 copies" links a
measure "100 copies with one start" copies b
measure "tests, 3 at a time" tests 3
measure "tests, 5 at a time" tests 5
sudo spctl --master-disable; sudo spctl --global-disable
sudo /usr/sbin/DevToolsSecurity -enable
spctl --status
measure "after the change: 100 copies with one start" copies c
measure "after the change: tests, 3 at a time" tests 3
measure "after the change: tests, 5 at a time" tests 5
exit 0
