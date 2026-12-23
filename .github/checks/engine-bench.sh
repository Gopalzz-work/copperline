#!/usr/bin/env bash
# Measure lookups and previews against a full recomputation, and the inspection
# against the build of an earlier revision, on this machine. Both builds have the
# same compiler and options. Raw times stay in evidence/benchmark.
#   engine-bench.sh [<checkout-of-the-earlier-revision>] [<benchmark-option>...]
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
baseline=""
if [[ $# -gt 0 && "$1" != --* ]]; then
  baseline="$(cd -P "$1" && pwd -P)"
  shift
fi
cd "$repo_root"
build="$repo_root/build/benchmark"
out="$repo_root/evidence/benchmark"
if [[ -e "$out" ]]; then
  echo "engine-bench.sh: $out exists. Move it first." >&2
  exit 1
fi
bun --no-install engine/bench/bench-test.mjs

configure() {
  cmake -S "$1" -B "$2" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCOPPERLINE_REAL_KICAD_TESTS=OFF
}
configure "$repo_root" "$build"
cmake --build "$build" --target copperline copperline-bench-fixture \
  copperline-session-bench
options=(--build "$build" --output "$out")
if [[ -n "$baseline" ]]; then
  configure "$baseline" "$build/baseline"
  cmake --build "$build/baseline" --target copperline
  options+=(--baseline "$build/baseline/copperline")
fi
bun --no-install engine/bench/bench.mjs "${options[@]}" "$@"
{
  git rev-parse HEAD
  if [[ -n "$baseline" ]]; then git -C "$baseline" rev-parse HEAD; fi
} > "$out/revisions.txt"
