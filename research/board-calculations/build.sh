#!/usr/bin/env bash
# Build one C program of this directory with the calculators: build.sh sweep2.c /tmp/sweep2
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
cd "$here/../.."
gcc -O2 -D_DEFAULT_SOURCE -std=c11 -Iengine/src "$here/$1" engine/src/calc.c \
  engine/src/calc_{field,field_grid,field_solve,field_width,return,via}.c engine/src/text.c "$here/stub.c" -lm -o "$2"
