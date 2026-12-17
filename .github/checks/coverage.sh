#!/usr/bin/env bash
set -euo pipefail
export LLVM_PROFILE_FILE="$PWD/evidence/%m-%p.profraw"
cmake -S .ci-fixture/prototype -B instrumented -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_FLAGS="-fprofile-instr-generate -fcoverage-mapping"
cmake --build instrumented
ctest --test-dir instrumented --no-tests=error --output-on-failure
llvm-profdata merge -sparse evidence/*.profraw -o coverage.profdata
for target in importer order spacing; do
  llvm-cov export -summary-only -instr-profile=coverage.profdata "instrumented/$target" \
    ".ci-fixture/prototype/$target.c" > "evidence/$target.json"
  # Prototype regression floors only. Review production thresholds separately.
  jq -e --arg file "/prototype/$target.c" '
    [.data[].files[] | select(.filename | endswith($file)) | .summary] |
    length == 1 and (.[0] | .lines.count > 0 and .branches.count > 0 and
      .lines.percent >= 75 and .branches.percent >= 55)
  ' "evidence/$target.json"
done
