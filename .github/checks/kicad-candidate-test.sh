#!/usr/bin/env bash
# Prove that kicad-candidate.sh fails when it must. KiCad is a script that
# changes only the version in the file, or does something wrong.
# Usage: kicad-candidate-test.sh <copperline-executable>
set -euo pipefail

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
engine="$(realpath -- "${1:?Usage: kicad-candidate-test.sh <copperline-executable>}")"
work="$(mktemp -d)"
evidence="$repo_root/evidence/kicad-candidate"
# The results of the stub must not stay, also when a case fails.
trap 'rm -rf -- "$work" "$evidence"' EXIT
result="$evidence/result.json"
tested="$(jq -er '.version' "$repo_root/profiles/kicad-10-builds.json")"
next="$(( ${tested%%.*} + 1 ))"

# try <label> <exit> <result> <text in the output> <version> <commands for a file $file>
try() {
  local label="$1" expected="$2" name="$3" text="$4" status=0
  {
    printf '#!/usr/bin/env bash\nset -eu\nif [[ "$1" = version ]]; then\n'
    printf '  %s\n  exit 0\nfi\nfile="${@: -1}"\n%s\n' "$5" "$6"
  } > "$work/kicad-cli"
  chmod +x "$work/kicad-cli"
  COPPERLINE_CANDIDATE_CLI="$work/kicad-cli" \
    bash "$repo_root/.github/checks/kicad-candidate.sh" "$engine" > "$work/log" 2>&1 || status=$?
  if [[ "$status" -ne "$expected" ]] || ! grep -Fq -- "$text" "$work/log" \
      || [[ "$(jq -r .result "$result")" != "$name" ]]; then
    cat "$work/log" >&2
    echo "FAIL ${label}: exit ${status}, result $(jq -c . "$result")" >&2
    exit 1
  fi
  echo "PASS ${label}"
}
candidate="echo 'Version: ${next}.0.0-rc1, release build'"
# The stub always saves the same small board, because it cannot convert one.
board="$repo_root/fixtures/boards/kicad-10/current/zone-defaults.kicad_pcb"
write="cp -- '${board}' \"\$file\"; sed -i 's/(generator_version \"[^\"]*\")/(generator_version \"${next}.0\")/' \"\$file\""
try 'a good candidate' 0 passed 'PASS KiCad candidate' "$candidate" "$write"
try 'a candidate that writes nothing' 1 failed 'KiCad did not save' "$candidate" ':'
try 'a candidate that fails' 1 failed 'KiCad did not save' "$candidate" "$write; exit 3"
try 'a new item' 1 failed 'brand_new' "$candidate" \
  "$write; sed -i '0,/(general/s//(general (brand_new 1)/' \"\$file\""
try 'a new format' 1 failed 'board_format_newer' "$candidate" \
  "$write; sed -i '0,/(version [0-9]*)/s//(version 29990101)/' \"\$file\""
try 'a stable version' 1 stable 'is stable' "echo 'Version: ${next}.0.0, release build'" "$write"
try 'the supported version' 1 failed 'expected KiCad' "echo 'Version: ${tested}-rc1'" "$write"
try 'no version' 1 failed 'expected KiCad' 'true' "$write"
try 'a program that cannot start' 1 failed 'is not known' 'exit 9' "$write"
echo 'PASS kicad-candidate-test'
