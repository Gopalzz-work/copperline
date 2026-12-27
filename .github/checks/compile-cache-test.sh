#!/usr/bin/env bash
# Prove that compile-cache.sh gives no wrong object. Each case changes one thing
# and compares the result with a build without the cache.
# Usage: compile-cache-test.sh (needs cmake, ninja, ccache and the compiler in CC)
set -euo pipefail
root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
work="$(mktemp -d)"
cleanup() {
  rm -r -- "$work"
  if [[ -n "${CMAKE_C_COMPILER_LAUNCHER:-}" ]]; then compile_cache_end > /dev/null || true; fi
}
unset CMAKE_C_COMPILER_LAUNCHER
trap cleanup EXIT
fail() {
  echo "compile cache test failure: $*" >&2
  exit 1
}
command -v ccache > /dev/null || fail "ccache is missing"
source "$root/.github/checks/compile-cache.sh"

mkdir "$work/src" "$work/bin"
real_cc="$(command -v "${CC:-cc}")"
printf '#!/bin/sh\nexec "%s" "$@"\n' "$real_cc" > "$work/bin/compiler"
chmod +x "$work/bin/compiler"
printf '#define VALUE 1\n' > "$work/src/value.h"
printf '#include "value.h"\n#include <stdio.h>\nint other(void);\nint main(void) { printf("%%d %%d\\n", VALUE + EXTRA, other()); return 0; }\n' > "$work/src/main.c"
printf 'int other(void) { return 50; }\n' > "$work/src/other.c"
cat > "$work/src/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.22)
project(sample C)
set(EXTRA 0 CACHE STRING "")
add_executable(sample main.c other.c)
target_compile_definitions(sample PRIVATE EXTRA=${EXTRA})
EOF
# build <name> <expected output> [cmake option...]: a new build directory.
build() {
  local name="$1" expected="$2" got
  shift 2
  cmake -S "$work/src" -B "$work/$name" -G Ninja "-DCMAKE_C_COMPILER=$work/bin/compiler" \
    -DCMAKE_BUILD_TYPE=Release "$@" > "$work/log" 2>&1 || { cat "$work/log" >&2; fail "$name: configuration"; }
  ccache --zero-stats > /dev/null
  cmake --build "$work/$name" > "$work/log" 2>&1 || { cat "$work/log" >&2; fail "$name: build"; }
  got="$("$work/$name/sample")"
  [[ "$got" == "$expected" ]] || fail "$name: the program prints '$got', expected '$expected'"
  hits="$(($(compile_cache_number direct_cache_hit) + $(compile_cache_number preprocessed_cache_hit)))"
  misses="$(compile_cache_number cache_miss)"
}
expect() {
  [[ "$hits $misses" == "$2" ]] || fail "$1: $hits hits and $misses misses, expected $2"
  echo "PASS compile cache: $1"
}

# A cache and settings of the caller are not used.
export CCACHE_DIR="$work/foreign" CCACHE_SLOPPINESS=include_file_mtime CCACHE_RECACHE=1
compile_cache_start > /dev/null
[[ "$CCACHE_DIR" != "$work/foreign" && -z "${CCACHE_SLOPPINESS:-}${CCACHE_RECACHE:-}" ]] ||
  fail "the cache has settings of the caller"
build first "1 50"
expect "a new cache is empty" "0 2"
build second "1 50"
expect "an equal build in another directory" "2 0"
CCACHE_DISABLE=1 build clean "1 50"
diff <(compile_cache_objects "$work/first") <(compile_cache_objects "$work/second") ||
  fail "the objects of the first and the second build are different"
diff <(compile_cache_objects "$work/clean") <(compile_cache_objects "$work/second") ||
  fail "the objects of a build without the cache are different"
echo "PASS compile cache: the bytes are equal to a build without the cache"
build flag "11 50" -DEXTRA=10
expect "another flag" "1 1"
printf '#define VALUE 2\n' > "$work/src/value.h"
build header "2 50"
expect "another header" "1 1"
# The same options, but another program with the name of the compiler.
printf '#!/bin/sh\nexec "%s" -UEXTRA -DEXTRA=20 "$@" -UEXTRA -DEXTRA=30\n' "$real_cc" > "$work/bin/compiler"
build compiler "32 50"
expect "another compiler" "0 2"
compile_cache_check "$work/compiler" || fail "the check refuses a correct cache"

# A damaged entry is not used, and the program is correct.
# An entry with an object starts with the magic number ccac, version 1 and type 0. The
# names say this only in old versions: ccache 4.9 ends them with "R", 4.14 does not.
entries() {
  find "$CCACHE_DIR" -type f ! -name stats | LC_ALL=C sort | while IFS= read -r entry; do
    [[ "$(od -An -tx1 -N4 "$entry" | tr -d ' \n')" != ccac0100 ]] || printf '%s\n' "$entry"
  done
}
# fill <build>: an empty cache gets the two objects of this build, and no other entry. A
# configuration of CMake also compiles a file, so this does not configure.
fill() {
  ccache --clear > /dev/null
  cmake --build "$work/$1" --target clean > /dev/null
  cmake --build "$work/$1" > /dev/null
  [[ "$(entries | grep -c .)" == 2 ]] ||
    fail "$(entries | grep -c .) entries with an object, expected 2: $(find "$CCACHE_DIR" -type f | sed -n 1,20p)"
}
fill compiler
while IFS= read -r entry; do
  chmod u+w "$entry"
  size="$(wc -c < "$entry")"
  printf 'XXXX' | dd of="$entry" bs=1 seek="$((size / 2))" conv=notrunc 2> /dev/null
done < <(entries)
build damaged "32 50"
expect "damaged entries are not used" "0 2"

# A wrong object with a correct checksum: the check of the job must find it.
build wrong "32 50"
expect "the repaired cache" "2 0"
fill wrong
main_entry="$(entries | sed -n 1p)"
other_entry="$(entries | sed -n 2p)"
cp "$main_entry" "$work/entry"
cp -f "$other_entry" "$main_entry"
cp -f "$work/entry" "$other_entry"
if compile_cache_check "$work/wrong" > "$work/log" 2>&1; then
  cat "$work/log" >&2
  fail "the check accepts two exchanged objects"
fi
echo "PASS compile cache: exchanged objects are refused: $(sed -n 1p "$work/log")"
directory="$CCACHE_DIR"
compile_cache_end > /dev/null
[[ ! -e "$directory" && -z "${CMAKE_C_COMPILER_LAUNCHER:-}" ]] || fail "the cache is not removed"
echo "PASS compile cache test"
