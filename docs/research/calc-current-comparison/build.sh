#!/usr/bin/env bash
# Build one comparison program with the calculators of this repository.
# Usage: build.sh <random/name.c or boards/name.c> <output file>
set -euo pipefail
here="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
root="$(cd -P "$here/../../.." && pwd -P)"
cd "$root"
drawing=()
if [[ "$1" == random/* ]]; then
  drawing=(engine/tests/test_calc_copper_drawing.c engine/tests/test_calc_heat_drawing.c)
fi
gcc -std=c11 -O2 -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -Iengine/src -Iengine/tests \
  engine/src/calc_copper*.c engine/src/calc_heat.c engine/src/calc.c engine/src/text.c \
  engine/src/platform/posix.c engine/src/platform/interrupt.c engine/src/platform/list_common.c \
  "${drawing[@]}" "$here/$1" -lm -o "$2"
