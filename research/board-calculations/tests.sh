#!/usr/bin/env bash
# Build and run the seven calculator tests without CMake.
# tests.sh          gcc -O2
# tests.sh memory   clang with MemorySanitizer: finds the use of memory that nobody wrote
# tests.sh address  clang with AddressSanitizer and UndefinedBehaviorSanitizer
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
cd "$here/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
case "${1:-plain}" in
  plain) build=(gcc -O2) ;;
  memory) build=(clang -g -O1 -fsanitize=memory -fno-sanitize-recover=all) ;;
  address) build=(clang -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all) ;;
  *) echo "usage: tests.sh [memory|address]" >&2; exit 2 ;;
esac
failed=0
for test in calc calc_field calc_field_band calc_field_width calc_via calc_return calc_examples; do
  "${build[@]}" -std=c11 -Iengine/src "engine/tests/test_$test.c" engine/src/calc.c \
    engine/src/calc_{field,field_grid,field_solve,field_width,return,via}.c engine/src/text.c "$here/stub.c" \
    -lm -o "$out/$test"
  "$out/$test" || failed=1
done
exit "$failed"
