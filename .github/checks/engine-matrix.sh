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

revision="$(git rev-parse HEAD)"
expected="${CANDIDATE_REVISION:-$revision}"
if [[ "$revision" != "$expected" ]]; then
  echo "Checked-out revision ${revision} is not candidate revision ${expected}" | tee -a "$log" >&2
  exit 1
fi

cc_name="${CC:-cc}"
{
  echo "revision=${revision}"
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
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
run_logged cmake --build "$build"

junit="$repo_root/evidence/matrix/junit-${mode}.xml"
rm -f -- "$junit"
run_logged ctest --test-dir "$build" --no-tests=error --output-on-failure \
  --output-junit "$junit"
run_logged cmake -DJUNIT="$junit" -DPLATFORM=posix -DSYNTHETIC_ONLY=ON \
  "-DRESULT=$repo_root/evidence/matrix/check-${mode}.json" \
  -P .github/checks/check-junit.cmake

cat > "$repo_root/evidence/matrix/meta-${mode}.json" <<EOF
{"schema":"copperline.engine-matrix.v1","revision":"${revision}","mode":"${mode}","platform":"posix","compiler":"${cc_name}"}
EOF
