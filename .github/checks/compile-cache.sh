#!/usr/bin/env bash
# One compile cache for all builds of one job. A build with the same compiler, flags and
# sources as an earlier one gets the objects that this job has compiled. Tests such as
# unit_cmake_config need it only if the build has its own flags: without them, they link the
# core library of their own build (engine/cmake/CopperlineTestCore.cmake).
#
# The cache is a new, empty directory in each job. No job reads the objects of
# another job or run, so an old or a foreign object cannot be in it. The key has the
# content of the compiler, the flags and the content of each file that the compiler
# reads. An entry with a wrong checksum is not used.
# Usage: source compile-cache.sh, then
#   compile_cache_start            Make the cache. The builds after this use it.
#   compile_cache_check <build>    Remove the objects of this build, get them from
#                                  the cache and require the same bytes.
#   compile_cache_end              Print the numbers and remove the cache.

compile_cache_start() {
  local name
  # A setting of the caller could make the key weaker.
  for name in $(compgen -e CCACHE_ || true); do
    unset "$name"
  done
  unset CMAKE_C_COMPILER_LAUNCHER
  if ! command -v ccache > /dev/null; then
    echo "compile cache: ccache is not installed, so each build compiles all sources"
    return 0
  fi
  CCACHE_DIR="$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/copperline-ccache.XXXXXX")" || return 1
  export CCACHE_DIR
  # No setting comes from a file of the computer, and there is no second storage.
  export CCACHE_CONFIGPATH="$CCACHE_DIR/ccache.conf"
  : > "$CCACHE_CONFIGPATH" || return 1
  export CCACHE_COMPILERCHECK=content CCACHE_MAXSIZE=2G
  export CMAKE_C_COMPILER_LAUNCHER=ccache
  echo "compile cache: ${CCACHE_DIR}, $(ccache --version | sed -n 1p)"
}

# compile_cache_number <statistic>: the number from the machine-readable output.
compile_cache_number() {
  ccache --print-stats | awk -v name="$1" '$1 == name { print $2 }'
}

# The names and the hashes of the objects of a build.
compile_cache_objects() {
  (cd "$1" && find CMakeFiles -name '*.o' -type f | LC_ALL=C sort | xargs cmake -E sha256sum)
}

compile_cache_check() {
  local build="$1" before after misses start=$SECONDS
  [[ -n "${CCACHE_DIR:-}" ]] || return 0
  before="$(compile_cache_objects "$build")"
  if [[ -z "$before" ]]; then
    echo "compile cache failure: ${build} has no objects" >&2
    return 1
  fi
  cmake --build "$build" --target clean > /dev/null || return 1
  ccache --zero-stats > /dev/null || return 1
  cmake --build "$build" > /dev/null || return 1
  misses="$(compile_cache_number cache_miss)"
  after="$(compile_cache_objects "$build")"
  if [[ "$before" != "$after" ]]; then
    echo "compile cache failure: these objects are different from the first build:" >&2
    diff <(printf '%s\n' "$before") <(printf '%s\n' "$after") | sed -n 1,20p >&2
    return 1
  fi
  if [[ "$misses" != 0 ]]; then
    echo "compile cache failure: the cache did not have ${misses} objects of ${build}" >&2
    return 1
  fi
  echo "compile cache: $(grep -c . <<< "$before") objects from the cache are equal to the first build ($((SECONDS - start)) seconds)"
}

compile_cache_end() {
  [[ -n "${CCACHE_DIR:-}" && -d "$CCACHE_DIR" ]] || return 0
  ccache --show-stats || return 1
  # The marker of the function above, so no other directory is removed.
  case "${CCACHE_DIR##*/}" in
    copperline-ccache.*) rm -r -- "$CCACHE_DIR" ;;
    *) echo "compile cache failure: ${CCACHE_DIR} is not from this script" >&2; return 1 ;;
  esac
  unset CCACHE_DIR CCACHE_CONFIGPATH CCACHE_COMPILERCHECK CCACHE_MAXSIZE CMAKE_C_COMPILER_LAUNCHER
}
