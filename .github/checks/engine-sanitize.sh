#!/usr/bin/env bash
# Build and test the owned engine with AddressSanitizer and UndefinedBehaviorSanitizer
# together on a supported host. Logs and the JUnit report are retained.
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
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
run_logged cmake -S . -B "$build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER="$cc_name" \
  "-DCMAKE_C_FLAGS=${san_flags}" \
  "-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined" \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF
run_logged cmake --build "$build"

junit="$out/junit.xml"
export ASAN_OPTIONS="abort_on_error=1:detect_leaks=1"
export UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"
# Four tests at a time, because a hosted runner has four processors. One after the
# other, the tests needed 23 of the 25 minutes of the hosted job.
set +e
ctest --test-dir "$build" --parallel 4 --no-tests=error --output-on-failure --output-junit "$junit" 2>&1 | tee -a "$log"
ctest_rc=${PIPESTATUS[0]}
set -e
if [[ "$ctest_rc" -ne 0 ]]; then
  echo "ASan+UBSan tests failed (${ctest_rc}); see ${out}" >&2
  exit 1
fi
run_logged cmake -DJUNIT="$junit" -DPLATFORM=posix -DSYNTHETIC_ONLY=ON \
  "-DRESULT=$out/junit-check.json" -P .github/checks/check-junit.cmake
cat > "$out/result.json" <<EOF
{"schema":"copperline.sanitizer.v1","ok":true,"revision":"${revision}","tree":"${tree}","worktree":"clean","compiler":"${cc_name}","sanitizers":["address","undefined"],"flags":"${san_flags}","junit":"${junit}","log":"${log}"}
EOF
echo "PASS ASan+UBSan: ${out}/result.json"
