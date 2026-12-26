#!/usr/bin/env bash
# Join the results of the parts of the production tests.
# Usage: production-parts.sh <directory> <revision> <junit-report>
#   Require the evidence of each part, and write one report of all tests.
#
# One job for all tests needed 897 of its 1130 seconds for them (run 51890938850).
# test-parts.cmake gives each test to one part, also a new test. Only the two tests that
# install and remove the program run in each part.
#
# This script does not believe the parts. It calculates the tests of each part again. It
# fails if a test is in no part or in two parts, if a part has another program,
# another list of tests or another revision, or if a test did not run and pass.
set -euo pipefail

checks="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
# The workflow has the same number.
parts=4
fixtures='^(production_install|production_cleanup)$'

fail() {
  echo "production parts failure: $*" >&2
  exit 1
}

# The names of all tests in a list. The number of names must be the total of ctest.
names() {
  local total
  sed -nE 's/^ *Test +#[0-9]+: +([^ ]+).*$/\1/p' "$1"
  total="$(sed -nE 's/^Total Tests: ([0-9]+)$/\1/p' "$1")"
  [[ "$(grep -cE '^ *Test +#[0-9]+: ' "$1")" = "$total" && "$total" != 0 ]] ||
    fail "the list of tests is not complete: $1"
}

[[ $# -eq 3 ]] || fail "usage: production-parts.sh <directory> <revision> <junit-report>"

input="$1"
revision="$2"
report="$3"
[[ -d "$input" ]] || fail "the evidence of the parts is missing: $input"
work="$(mktemp -d)"
trap 'rm -r -- "$work"' EXIT
found="$(find "$input" -mindepth 1 -maxdepth 1 -exec basename {} ';' | LC_ALL=C sort | tr '\n' ' ')"
[[ "$found" = "$(seq -s ' ' 1 "$parts") " ]] ||
  fail "the evidence must have the parts 1 to $parts, but it has: $found"

first="$input/1"
[[ -s "$first/tests.txt" ]] || fail "part 1 has no list of tests"
names "$first/tests.txt" | LC_ALL=C sort > "$work/all"
[[ -z "$(uniq -d "$work/all")" ]] || fail "two tests have one name: $(uniq -d "$work/all")"
: > "$work/body"
for part in $(seq 1 "$parts"); do
  dir="$input/$part"
  for name in tests.txt junit.xml revision.txt copperline executable.sha256; do
    [[ -s "$dir/$name" ]] || fail "part $part has no $name"
  done
  grep -qx "revision=$revision" "$dir/revision.txt" ||
    fail "part $part does not have the revision $revision"
  cmp -s "$first/tests.txt" "$dir/tests.txt" || fail "part $part has another list of tests"
  digest="$(sha256sum "$dir/copperline" | cut -d ' ' -f 1)"
  [[ "$digest" = "$(tr -d ' \r\n' < "$dir/executable.sha256")" ]] ||
    fail "part $part did not test the program that it gives"
  cmp -s "$first/copperline" "$dir/copperline" ||
    fail "part $part tested another program than part 1. If the runners had different images, run all jobs again"

  # ctest writes each character < of the output of a test as &lt;.
  xml="$dir/junit.xml"
  [[ "$(grep -c '^<testsuite ' "$xml")" = 1 && "$(tail -n 1 "$xml")" = '</testsuite>' ]] ||
    fail "the report of part $part is not complete"
  if grep -qE '<(failure|error|skipped)' "$xml"; then
    fail "the report of part $part has a failed or skipped test"
  fi
  sed -nE 's/^\t<testcase name="([^"]*)" .*status="([^"]*)".*$/\1 \2/p' "$xml" > "$work/part"
  [[ "$(grep -c '<testcase ' "$xml")" = "$(wc -l < "$work/part")" ]] ||
    fail "the report of part $part has a test without a name or a status"
  if grep -qv ' run$' "$work/part"; then
    fail "part $part has tests that did not pass: $(grep -v ' run$' "$work/part" | tr '\n' ' ')"
  fi
  cut -d ' ' -f 1 "$work/part" | LC_ALL=C sort > "$work/ran"
  expression="$(cmake "-DTESTS=$first/tests.txt" "-DPART=$part/$parts" -DKIND=production \
    -P "$checks/test-parts.cmake")" || fail "part $part has no tests"
  grep -E -- "$expression" "$work/all" > "$work/expected"
  diff "$work/expected" "$work/ran" > "$work/diff" ||
    fail "part $part does not have each of its tests one time: $(sed -n 's/^</missing/p;s/^>/not expected/p' "$work/diff" | tr '\n' ' ')"
  # Keep the two fixtures of part 1 only, so each test is in the report one time.
  awk -v part="$part" -v fixtures="$fixtures" '
    /^\t<testcase / {
      name = $0; sub(/^[^"]*"/, "", name); sub(/".*/, "", name)
      keep = part == 1 || name !~ fixtures }
    /^<\/testsuite>/ { keep = 0 }
    keep { print }
    /^\t<\/testcase>/ { keep = 0 }' "$xml" >> "$work/body"
done
sed -nE 's/^\t<testcase name="([^"]*)" .*$/\1/p' "$work/body" | LC_ALL=C sort > "$work/joined"
diff "$work/all" "$work/joined" > "$work/diff" ||
  fail "the joined report does not have each test one time: $(tr '\n' ' ' < "$work/diff")"

{
  printf '<?xml version="1.0" encoding="UTF-8"?>\n<testsuite name="production"\n'
  printf '\ttests="%s"\n\tfailures="0"\n\tdisabled="0"\n\tskipped="0"\n\t>\n' \
    "$(wc -l < "$work/joined")"
  cat "$work/body"
  printf '</testsuite>\n'
} > "$report"
echo "PASS production parts: $(wc -l < "$work/joined") tests in $parts parts, one program $digest"
