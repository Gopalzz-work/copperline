#!/usr/bin/env bash
# Property test of production-parts.sh. Each test of the build is in one part, for
# lists of different lengths. "join" accepts complete evidence only: each planted
# fault must fail with its own message.
set -euo pipefail

checks="$(cd -P "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
root="$(mktemp -d)"
trap 'rm -r -- "$root"' EXIT
revision=1111111111111111111111111111111111111111
parts="$(sed -n 's/^parts=//p' "$checks/production-parts.sh")"

fail() {
  echo "production parts property failure: $*" >&2
  exit 1
}

# Write a list as "ctest --show-only" does: <file> <number of tests>. The first
# tests are those with a known cost.
write_list() {
  local names=(production_install production_cleanup)
  mapfile -t -O 2 names < <(awk -v kind=production '$1 == "test" { for (i = 2; i <= NF; i++) if ($i == kind) column = i }
    column && $1 != "test" && $column != "-" { print $column, $1 }' "$checks/test-seconds.txt" |
    LC_ALL=C sort -k1,1nr -k2 | cut -d ' ' -f 2 | head -n $(($2 / 2)))
  while [[ "${#names[@]}" -lt "$2" ]]; do names+=("unit_new_${#names[@]}"); done
  {
    printf 'Test project /build\n'
    local i
    for i in "${!names[@]}"; do printf '  Test %4s: %s\n' "#$((i + 1))" "${names[i]}"; done
    printf '\nTotal Tests: %s\n' "${#names[@]}"
  } > "$1"
}

# Write the evidence of all parts, as the jobs do.
write_parts() {
  local list="$1" part name expression
  rm -rf -- "$root/in"
  for part in $(seq 1 "$parts"); do
    mkdir -p "$root/in/$part"
    cp "$list" "$root/in/$part/tests.txt"
    printf 'revision=%s\ntree=2\nworktree=clean\n' "$revision" > "$root/in/$part/revision.txt"
    echo program > "$root/in/$part/copperline"
    sha256sum "$root/in/$part/copperline" | cut -d ' ' -f 1 > "$root/in/$part/executable.sha256"
    expression="$(cmake "-DTESTS=$list" "-DPART=$part/$parts" -DKIND=production \
      -P "$checks/test-parts.cmake")" || fail "part $part of $list"
    {
      printf '<?xml version="1.0" encoding="UTF-8"?>\n<testsuite name="Linux"\n\ttests="1"\n\t>\n'
      for name in $(sed -nE 's/^ *Test +#[0-9]+: (.*)$/\1/p' "$list" | grep -E -- "$expression"); do
        printf '\t<testcase name="%s" classname="%s" time="1" status="run">\n' "$name" "$name"
        printf '\t\t<system-out>&lt;testcase name="other"\n</system-out>\n\t</testcase>\n'
      done
      printf '</testsuite>\n'
    } > "$root/in/$part/junit.xml"
  done
}
join() {
  status=0
  bash "$checks/production-parts.sh" "$root/in" "$revision" "$root/report.xml" \
    > "$root/out" 2>&1 || status=$?
}

# The last part starts with the time of the hosted scripts, so a shorter list than 24
# tests can leave it without a test.
for count in 24 57 255 284; do
  write_list "$root/list" "$count"
  write_parts "$root/list"
  join
  [[ "$status" -eq 0 ]] || { cat "$root/out" >&2; fail "$count tests: complete evidence is refused"; }
  [[ "$(grep -c '^.<testcase ' "$root/report.xml")" -eq "$count" ]] || fail "$count tests: report"
  grep -q "tests=\"$count\"" "$root/report.xml" || fail "$count tests: total"
  [[ "$(sed -n 's/^.<testcase name="\([^"]*\)".*/\1/p' "$root/report.xml" | sort -u | wc -l)" -eq "$count" ]] ||
    fail "$count tests: a test is in the report two times"
  echo "PASS production parts: $count tests, each in one of $parts parts"
done

# <label> <expected message> <command that changes the evidence>
fault() {
  write_parts "$root/list"
  (cd "$root/in" && eval "$3")
  rm -f -- "$root/report.xml"
  join
  [[ "$status" -eq 1 ]] || fail "$1: exit $status"
  grep -q -- "$2" "$root/out" || { cat "$root/out" >&2; fail "$1: no text '$2'"; }
  [[ ! -e "$root/report.xml" ]] || fail "$1: a report without complete evidence"
  echo "PASS production parts: $1"
}
name="$(sed -n 's/^.<testcase name="\(unit_new_[^"]*\)".*/\1/p' "$root/in/2/junit.xml" | head -n 1)"
[[ -n "$name" ]] || fail "part 2 has no new test"
block="/^\\t<testcase name=\"$name\"/,/^\\t<\\/testcase>/"
fault "a part is missing" "must have the parts" 'rm -r 3'
fault "a part more" "must have the parts" 'cp -r 1 5'
fault "a test is in no part" "part 2 does not have each of its tests" "sed -i '$block d' 2/junit.xml"
fault "a test is in two parts" "part 3 does not have each of its tests" \
  "sed -n '$block p' 2/junit.xml > x; sed -i '4r x' 3/junit.xml; rm x"
fault "a test ran two times" "part 2 does not have each of its tests" \
  "sed -n '$block p' 2/junit.xml > x; sed -i '4r x' 2/junit.xml; rm x"
fault "a fixture is missing" "part 4 does not have each of its tests" \
  "sed -i 's/name=\"production_cleanup\"/name=\"unit_other\"/' 4/junit.xml"
fault "a test failed" "did not pass: $name fail" \
  "sed -i '/name=\"$name\"/s/status=\"run\"/status=\"fail\"/' 2/junit.xml"
fault "a test did not run" "did not pass: $name notrun" \
  "sed -i '/name=\"$name\"/s/status=\"run\"/status=\"notrun\"/' 2/junit.xml"
fault "a failure element" "failed or skipped" "sed -i '$block s/<system-out>/<failure message=\"\"\/><system-out>/' 2/junit.xml"
fault "a report without an end" "not complete" "sed -i '\$ d' 2/junit.xml"
fault "a build with another test" "another list of tests" "sed -i 's/$name/unit_more/' 2/tests.txt"
fault "a list that is not complete" "list of tests is not complete" "sed -i '/$name/d' */tests.txt"
fault "another program" "another program than part 1" \
  'echo other > 4/copperline; sha256sum 4/copperline | cut -d " " -f 1 > 4/executable.sha256'
fault "a program that was not tested" "did not test the program" 'echo other > 2/copperline'
fault "another revision" "does not have the revision" "sed -i 's/revision=1/revision=2/' 3/revision.txt"
fault "no report" "has no junit.xml" 'rm 4/junit.xml'

for arguments in "" "$root/in" "$root/in $revision" "$root/none $revision $root/report.xml" "$root/in $revision $root/report.xml x"; do
  # shellcheck disable=SC2086
  if bash "$checks/production-parts.sh" $arguments > "$root/out" 2>&1; then
    fail "accepted: $arguments"
  fi
done
echo "PASS production parts: wrong arguments"
