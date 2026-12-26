#!/usr/bin/env bash
# Prove that the leak check with lsan-roots.c finds the same leaks as the original
# LeakSanitizer. engine-sanitize.sh runs this before its tests.
# Usage: engine-sanitize-test.sh <new directory>
# The directory then has lsan-roots.o and lsan-roots.flags for the build.
set -euo pipefail

checks="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
work="${1:?usage: engine-sanitize-test.sh <new directory>}"
mkdir -p "$work"
work="$(cd -P "$work" && pwd -P)"
cc="${CC:-clang}"
export ASAN_OPTIONS="detect_leaks=1"
unset LSAN_OPTIONS
fail() {
  echo "FAIL leak check property: $*" >&2
  exit 1
}

strict=(-std=c11 -O2 -Wall -Wextra -Werror -Wconversion -Wshadow)
name=_ZN6__lsan15ScanGlobalRangeEmmPN11__sanitizer18InternalMmapVectorImEE
flags="$work/lsan-roots.o -Wl,--wrap=$name"
"$cc" "${strict[@]}" -c "$checks/lsan-roots.c" -o "$work/lsan-roots.o"
"$cc" "${strict[@]}" -DCP_PAGE_MAP='"/does-not-exist"' -c "$checks/lsan-roots.c" -o "$work/no-map.o"
"$cc" -std=c11 -g -O0 -Wall -Wextra -Werror -fsanitize=address,undefined \
  -c "$checks/lsan-roots-test.c" -o "$work/test.o"
link() { "$cc" -fsanitize=address,undefined "$work/test.o" -o "$work/$1" "${@:2}"; }
link original
# $flags has two words.
# shellcheck disable=SC2086
link used $flags
link no-map "$work/no-map.o" "-Wl,--wrap=$name"

# A runtime without this function must stop the link.
sed 's/ScanGlobalRangeEmm/ScanGlobalRangeEm/' "$checks/lsan-roots.c" > "$work/other.c"
"$cc" "${strict[@]}" -c "$work/other.c" -o "$work/other.o"
if link other "$work/other.o" "-Wl,--wrap=${name/RangeEmm/RangeEm}" > "$work/other.log" 2>&1; then
  fail "the link does not need the search function of LeakSanitizer"
fi
grep -Fq "undefined reference" "$work/other.log" || fail "the link failed for another reason"

# The number of page faults shows that the unused pages are not read.
run() {
  local program="$1" place="$2" code=0
  /usr/bin/env bash -c 'ulimit -c 0; "$@"' run "$work/$program" "$place" > "$work/run.log" 2>&1 || code=$?
  if [[ "$code" -eq 0 ]]; then
    [[ ! -s "$work/run.log" ]] || fail "$program, $place: a message without a failure"
    echo clean
  elif grep -Eq '^SUMMARY: AddressSanitizer: 77 byte\(s\) leaked in 1 allocation' "$work/run.log"; then
    echo leak
  else
    cat "$work/run.log" >&2
    fail "$program, $place: exit $code without the planted leak"
  fi
}
for proof in none:clean lost:leak overwritten:leak bss:clean data:clean first:clean late:clean \
    page-start:clean page-end:clean thread:clean chain:clean swap:clean; do
  place="${proof%:*}"
  expected="${proof#*:}"
  for program in original used no-map; do
    found="$(run "$program" "$place")"
    [[ "$found" == "$expected" ]] || fail "$program, $place: $found, expected $expected"
  done
  echo "PASS leak check property $place: $expected, as the original LeakSanitizer"
done

# The kernel counts the pages that each program reads. The array has 48,828 pages.
faults() {
  bash -c 'read -r -a before < /proc/self/stat; "$1" none; read -r -a after < /proc/self/stat
    echo $((after[10] - before[10]))' faults "$work/$1"
}
original="$(faults original)"
used="$(faults used)"
no_map="$(faults no-map)"
[[ "$original" -gt 48000 && "$no_map" -gt 48000 ]] ||
  fail "the full search reads too few pages: $original, $no_map"
[[ "$used" -lt 24000 ]] || fail "lsan-roots.c has no effect: $used pages"
echo "PASS leak check property pages: original $original, used $used, without a page map $no_map"
printf '%s\n' "$flags" > "$work/lsan-roots.flags"
echo "PASS leak check properties: $work"
