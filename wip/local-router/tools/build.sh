#!/bin/bash
# Build and run the unfinished board part of the router against a normal build.
# Use: wip/local-router/tools/build.sh BUILD [OUT]. BUILD is a CMake build folder with
# libcopperline_core.a of a tree that also has dsn_board.h and dsn_rules.h (ticket T16).
set -euo pipefail
wip=$(cd "$(dirname "$0")/.." && pwd); root=$(cd "$wip/../.." && pwd)
build=$1; out=${2:-$build/route_board}; mkdir -p "$out"
flags="-std=c11 -g -O1 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow"
paths="-I$wip/engine/src -I$root/engine/src -I$root/engine/tests"
for file in "$wip"/engine/src/route_board*.c; do
    ${CC:-gcc} $flags $paths -c "$file" -o "$out/$(basename "$file" .c).o"
done
${CC:-gcc} $flags $paths -o "$out/test_route_board" "$wip/engine/tests/test_route_board.c" \
    "$out"/route_board*.o "$build/libcopperline_core.a" -lm
"$out/test_route_board"
