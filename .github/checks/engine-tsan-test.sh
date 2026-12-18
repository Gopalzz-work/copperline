#!/usr/bin/env bash
# Self-test for the TSan gate source detection and fail-closed empty input.
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
out="$repo_root/evidence/tsan"
mkdir -p "$out"
tmp_root="$(mktemp -d)"
cleanup() { rm -rf -- "$tmp_root"; }
trap cleanup EXIT
fail() {
  echo "TSan gate self-test failure: $*" >&2
  exit 1
}

mkdir -p "$tmp_root/marker" "$tmp_root/clean" "$tmp_root/empty"
printf 'void f(void) { (void)pthread_create(0, 0, 0, 0); }\n' > "$tmp_root/marker/fake.c"
printf 'int main(void) { return 0; }\n' > "$tmp_root/clean/main.c"

COPPERLINE_TSAN_SOURCES="$tmp_root/marker" \
  bash .github/checks/engine-tsan.sh --detect-only "$out/selftest-marker.json"
grep -Fq '"threaded_code":true' "$out/selftest-marker.json" ||
  fail "thread marker was not detected"

COPPERLINE_TSAN_SOURCES="$tmp_root/clean" \
  bash .github/checks/engine-tsan.sh --detect-only "$out/selftest-clean.json"
grep -Fq '"threaded_code":false' "$out/selftest-clean.json" ||
  fail "thread-free source was not classified as clean"

if COPPERLINE_TSAN_SOURCES="$tmp_root/empty" \
    bash .github/checks/engine-tsan.sh --detect-only "$out/selftest-empty.json"; then
  fail "empty source directory was accepted"
fi
[[ ! -e "$out/selftest-empty.json" ]] || fail "empty source scan wrote a result"

echo "PASS TSan gate self-test: ${out}/selftest-marker.json"
