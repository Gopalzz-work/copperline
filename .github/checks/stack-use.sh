#!/usr/bin/env bash
# Measure the stack of the production program with GCC and -O3, and check it
# against the limits in docs/requirements.md: at most 16,384 bytes for one
# function and less than 32,768 bytes for one call path. The report is
# evidence/stack/stack.log. The C library, calls through a pointer, the Windows
# adapter and other compilers are not measured.
# Usage: stack-use.sh [--self-test]
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
checks="$repo_root/.github/checks"
out="$repo_root/evidence/stack"
build="$repo_root/build/stack"
gcc="${STACK_GCC:-gcc}"

measure() {
  local known="$1"
  shift
  awk -v frame=16384 -v path=32768 -v known="$known" -f "$checks/stack-use.awk" "$@"
}

# Compile a small program and compare the exit status and the message.
expect() {
  local name="$1" want="$2" text="$3" known="$4" got=0
  (cd "$work" && "$gcc" -std=c11 -O0 -fcallgraph-info=su -c "$name.c" -o "$name.o")
  measure "$known" "$work/$name.ci" > "$work/$name.log" || got=$?
  if [[ "$got" -ne "$want" ]] || ! grep -qF -- "$text" "$work/$name.log"; then
    echo "stack-use self-test: $name gave $got, expected $want and '$text'" >&2
    cat "$work/$name.log" >&2
    exit 1
  fi
  if [[ "$text" != *"below the limit now" ]] && grep -qF 'stack-use: note:' "$work/$name.log"; then
    echo "stack-use self-test: $name has a wrong note" >&2
    exit 1
  fi
}

self_test() {
  work="$(mktemp -d)"
  trap 'rm -rf -- "$work"' EXIT
  local use='void use(char *p); '
  echo "$use void small(void) { char a[9000]; use(a); } void top(void) { char a[9000]; use(a); small(); }" > "$work/good.c"
  echo "$use void wide(void) { char a[17000]; use(a); }" > "$work/frame.c"
  echo "$use static void c(void) { char a[12000]; use(a); } static void b(void) { char a[12000]; use(a); c(); } void a(void) { char a[12000]; use(a); b(); }" > "$work/path.c"
  echo "$use void odd(int n); void even(int n) { char a[8]; use(a); if (n > 0) odd(n - 1); } void odd(int n) { if (n > 0) even(n - 1); }" > "$work/cycle.c"
  echo "$use void any(int n) { char a[n]; use(a); }" > "$work/array.c"
  echo "int value;" > "$work/none.c"
  sed 's/$/ void caller(void) { char d[9000]; use(d); a(); }/' "$work/path.c" > "$work/caller.c"
  printf 'a 37000\n' > "$work/enough.txt"
  printf 'a 37000\ncaller 46000\n' > "$work/both.txt"
  echo "a 36000" > "$work/less.txt"
  expect good 0 "2 functions, largest frame 90" ""
  expect frame 1 "wide has a frame of 17" ""
  expect path 1 "a path has 36" ""
  expect path 0 "known path" "$work/enough.txt"
  expect path 1 "a path has 36" "$work/less.txt"
  expect caller 1 "a path has 45" "$work/enough.txt"
  expect caller 0 "known path from caller" "$work/both.txt"
  expect good 0 "a is below the limit now" "$work/enough.txt"
  expect cycle 1 "calls itself" ""
  expect array 1 "any has an array without a fixed limit" ""
  expect none 2 "no function was measured" ""
}

(self_test)
if [[ "${1:-}" == "--self-test" ]]; then
  echo "PASS stack-use self-test"
  exit 0
fi

rm -rf -- "$build" "$out"
mkdir -p "$out"
log="$out/stack.log"
{
  "$gcc" --version | head -n 1
  cmake -S "$repo_root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER="$gcc" -DCMAKE_C_FLAGS=-fcallgraph-info=su \
    -DCOPPERLINE_REAL_KICAD_TESTS=OFF
  cmake --build "$build" --target copperline
} > "$log" 2>&1 || { tail -n 20 "$log" >&2; exit 1; }

mapfile -t graphs < <(find "$build/CMakeFiles/copperline_core.dir" "$build/CMakeFiles/copperline.dir" -name '*.ci' | sort)
objects="$(find "$build/CMakeFiles/copperline_core.dir" "$build/CMakeFiles/copperline.dir" -name '*.o' | wc -l)"
if [[ "${#graphs[@]}" -eq 0 || "${#graphs[@]}" -ne "$objects" ]]; then
  echo "stack-use: ${#graphs[@]} call graphs for $objects objects" | tee -a "$log" >&2
  exit 1
fi
if ! measure "$checks/stack-known.txt" "${graphs[@]}" | tee -a "$log"; then
  echo "stack check failed; see $log" >&2
  exit 1
fi
echo "PASS stack use: $log"
