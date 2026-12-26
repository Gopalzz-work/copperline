#!/usr/bin/env bash
# Build and test the owned engine with AddressSanitizer and UndefinedBehaviorSanitizer
# together on a supported host. Logs and the JUnit report are retained.
# Usage: engine-sanitize.sh [--part <k>/<n>]
# Without a part, all tests run. The hosted jobs run one part each.
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
source "$repo_root/.github/checks/sanitizer-parts.sh"
kind=linux-asan
sanitizer_part "$@"
out="$repo_root/evidence/sanitize"
build="$repo_root/build/sanitize"
rm -rf -- "$build" "$out"
mkdir -p "$out"

log="$out/sanitize.log"
: > "$log"
run_logged() {
  "$@" 2>&1 | tee -a "$log"
}

if ! bash "$repo_root/.github/checks/revision-guard.sh" "$repo_root" \
    "${CANDIDATE_REVISION:-}" "$log"; then
  exit 1
fi
revision="$(git rev-parse HEAD)"
tree="$(git rev-parse "HEAD^{tree}")"
cc_name="${CC:-clang}"
if ! command -v "$cc_name" >/dev/null 2>&1; then
  echo "sanitizer compiler is not installed: ${cc_name}" | tee -a "$log" >&2
  exit 1
fi

san_flags="-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all"
link_flags="-fsanitize=address,undefined"
# The leak check with lsan-roots.c reads only the memory that a program used. The
# test proves that it finds the same leaks. It is for the ASan runtime of Clang on
# Linux. All other builds use the original leak check, which needs more time.
if [[ "$(uname -s)" == Linux ]] && "$cc_name" --version | grep -q clang; then
  run_logged env CC="$cc_name" bash .github/checks/engine-sanitize-test.sh "$build/leak-check"
  link_flags="$link_flags $(cat "$build/leak-check/lsan-roots.flags")"
else
  echo "leak check: all global memory is read" | tee -a "$log"
fi
run_logged cmake -S . -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER="$cc_name" \
  "-DCMAKE_C_FLAGS=${san_flags}" \
  "-DCMAKE_EXE_LINKER_FLAGS=${link_flags}" \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF
run_logged cmake --build "$build"

junit="$out/junit.xml"
export ASAN_OPTIONS="abort_on_error=1:detect_leaks=1"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"
ctest_rc=0
sanitizer_tests "$build" "$out" "$log" || ctest_rc=$?
if [[ "$ctest_rc" -ne 0 ]]; then
  echo "ASan+UBSan tests failed (${ctest_rc}); see ${out}" >&2
  exit 1
fi
run_logged sanitizer_check "$out"
cat > "$out/result.json" <<EOF
{"schema":"copperline.sanitizer.v1","ok":true,"revision":"${revision}","tree":"${tree}","worktree":"clean","compiler":"${cc_name}","sanitizers":["address","undefined"],"flags":"${san_flags}","part":"${part:-all}","junit":"${junit}","log":"${log}"}
EOF
echo "PASS ASan+UBSan: ${out}/result.json"
