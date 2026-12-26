#!/usr/bin/env bash
# Divide the tests of the production build into parts, and join the results.
# Usage:
#   production-parts.sh select <part> <test-list>
#     Print the arguments of ctest for this part. The list is the output of
#     "ctest --show-only" for the complete build.
#   production-parts.sh join <directory> <revision> <junit-report>
#     Require the evidence of each part, and write one report of all tests.
#
# One job for all tests needed 897 of its 1130 seconds for them (run 51890938850).
# Each part gets the tests with the highest cost first, and each test goes to the
# part that has the lowest sum. So each test is in one part only, also a new test.
# Only the two tests that install and remove the program run in each part.
#
# "join" does not believe the parts. It calculates the tests of each part again. It
# fails if a test is in no part or in two parts, if a part has another program,
# another list of tests or another revision, or if a test did not run and pass.
set -euo pipefail

checks="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
parts=4
fixtures='^(production_install|production_cleanup)$'
# The last part also runs the hosted scripts of engine/parts. They needed 75
# seconds, one after the other, so they use the time of 4 processors.
scripts_cost=300

fail() {
  echo "production parts failure: $*" >&2
  exit 1
}

# Print "<part> <number> <name>" for each test of the list but the two fixtures.
assign() {
  awk -v fixtures="$fixtures" '
    FNR == NR { if ($0 !~ /^#/ && NF == 2) cost[$1] = $2; next }
    match($0, /^ *Test +#[0-9]+: /) {
      number = $0; sub(/^[^#]*#/, "", number); sub(/:.*/, "", number)
      name = substr($0, RLENGTH + 1); sub(/ .*/, "", name)
      if (name !~ fixtures) print (name in cost ? cost[name] : 2), number, name
    }' "$checks/production-times.txt" "$1" |
    LC_ALL=C sort -k1,1nr -k2,2n |
    awk -v parts="$parts" -v scripts="$scripts_cost" '
      BEGIN { sum[parts] = scripts }
      { best = 1
        for (i = 2; i <= parts; i++) if (sum[i] + 0 < sum[best] + 0) best = i
        sum[best] += $1
        print best, $2, $3 }'
}

# The names of all tests in a list. The number of names must be the total of ctest.
names() {
  local total
  sed -nE 's/^ *Test +#[0-9]+: +([^ ]+).*$/\1/p' "$1"
  total="$(sed -nE 's/^Total Tests: ([0-9]+)$/\1/p' "$1")"
  [[ "$(grep -cE '^ *Test +#[0-9]+: ' "$1")" = "$total" && "$total" != 0 ]] ||
    fail "the list of tests is not complete: $1"
}

if [[ "${1:-}" = select && $# -eq 3 ]]; then
  [[ "$2" =~ ^[1-9]$ && "$2" -le "$parts" ]] || fail "the part must be 1 to $parts"
  names "$3" > /dev/null
  numbers="$(assign "$3" | awk -v part="$2" '$1 == part { printf ",%s", $2 }')"
  [[ -n "$numbers" ]] || fail "part $2 has no tests"
  printf '%s\n' --tests-information "0,0,0$numbers"
  exit 0
fi
[[ "${1:-}" = join && $# -eq 4 ]] ||
  fail "usage: production-parts.sh select <part> <list>, or join <directory> <revision> <report>"

input="$2"
revision="$3"
report="$4"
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
assign "$first/tests.txt" > "$work/assigned"
: > "$work/cases"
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
  { awk -v part="$part" '$1 == part { print $3 }' "$work/assigned"
    grep -E "$fixtures" "$work/all"; } | LC_ALL=C sort > "$work/expected"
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
