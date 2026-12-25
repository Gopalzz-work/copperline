#!/usr/bin/env bash
# Build and test the owned engine on a hosted Linux or macOS runner.
# Usage: engine-matrix.sh <Debug|Release>
set -euo pipefail

mode="${1:-}"
case "$mode" in
  Debug|Release) ;;
  *)
    echo "Usage: engine-matrix.sh <Debug|Release>" >&2
    exit 2
    ;;
esac

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
cd "$repo_root"
mkdir -p evidence/matrix
log="$repo_root/evidence/matrix/engine-${mode}.log"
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

cc_name="${CC:-cc}"
{
  echo "mode=${mode}"
  echo "os=$(uname -s)"
  echo "cc=${cc_name}"
  "${cc_name}" --version 2>&1 | head -n 2 || true
  cmake --version 2>&1 | head -n 1 || true
} | tee -a "$log"

build="build/engine-${mode}"
rm -rf -- "$build"
run_logged cmake -S . -B "$build" -G Ninja \
  "-DCMAKE_BUILD_TYPE=${mode}" \
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF \
  -DCOPPERLINE_REAL_OMC_TESTS=OFF \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
run_logged cmake --build "$build"

junit="$repo_root/evidence/matrix/junit-${mode}.xml"
rm -f -- "$junit"
# One test for each processor: 4 on Linux and 3 on macOS. One after the other, the
# tests needed up to 1194 seconds (macOS Debug, run 51660951512).
run_logged ctest --test-dir "$build" --parallel "$(getconf _NPROCESSORS_ONLN)" \
  --no-tests=error --output-on-failure \
  --output-junit "$junit"
run_logged cmake -DJUNIT="$junit" -DPLATFORM=posix -DSYNTHETIC_ONLY=ON \
  "-DRESULT=$repo_root/evidence/matrix/check-${mode}.json" \
  -P .github/checks/check-junit.cmake

cat > "$repo_root/evidence/matrix/meta-${mode}.json" <<EOF
{"schema":"copperline.engine-matrix.v1","revision":"${revision}","tree":"${tree}","worktree":"clean","mode":"${mode}","platform":"posix","compiler":"${cc_name}"}
EOF
