#!/usr/bin/env bash
# Recognise the circuits on each KiCad demonstration board.
# Usage: board-recognition.sh <copperline-executable>
# The test program copperline-recognise-tests must be in the same directory.
#
# The boards come from the KiCad source repository at the commit that
# board-demos.sh uses. They are not part of this repository. The tested KiCad
# saves a copy of each board in the current format. The number of matches of each
# kind must be equal to the list in fixtures/recognition/demo-boards.txt. A
# person or agent examined the matches behind that list. If a change of a rule
# changes a number, examine the new or lost matches, then update the list.
# Optional environment for local use:
#   COPPERLINE_KICAD_SOURCE=<url-or-path>  Another clone that has the commit.
set -euo pipefail

commit='e432beac2668303194ba2040274f9e5efe773fc0'
expected_boards=19
source_url="${COPPERLINE_KICAD_SOURCE:-https://gitlab.com/kicad/code/kicad.git}"

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
engine="$(realpath -- "${1:?Usage: board-recognition.sh <copperline-executable>}")"
tests="$(dirname -- "$engine")/copperline-recognise-tests"
out="$repo_root/evidence/board-recognition"
rm -rf -- "$out"
mkdir -p "$out"

fail() {
  echo "board recognition failure: $*" | tee -a "$out/failure.log" >&2
  exit 1
}
for tool in git kicad-cli timeout xargs; do
  command -v "$tool" >/dev/null 2>&1 || fail "required tool is missing: ${tool}"
done
[[ -x "$tests" ]] || fail "the test program is not executable: ${tests}"

work="$(mktemp -d)"
cleanup() { rm -rf -- "$work"; }
trap cleanup EXIT
mkdir -p "$work/source" "$work/boards"

git -C "$work/source" init -q
git -C "$work/source" sparse-checkout set --no-cone '/demos/**/*.kicad_pcb'
fetched=0
for attempt in 1 2 3; do
  if git -C "$work/source" fetch -q --depth 1 --filter=blob:none "$source_url" "$commit"; then
    fetched=1
    break
  fi
  sleep "$((attempt * 5))"
done
[[ "$fetched" -eq 1 ]] || fail "cannot fetch the KiCad source"
git -C "$work/source" config remote.origin.url "$source_url"
git -C "$work/source" config remote.origin.promisor true
git -C "$work/source" config remote.origin.partialclonefilter blob:none
git -C "$work/source" -c advice.detachedHead=false checkout -q "$commit" \
  || fail "cannot check out the demonstration boards"
[[ "$(git -C "$work/source" rev-parse HEAD)" = "$commit" ]] \
  || fail "the checked-out commit is not ${commit}"

# Save and examine one board. Each KiCad has its own home and temporary
# directory, because parallel runs can disturb each other.
one_board() {
  local source="$1" name
  name="$(basename -- "$source" .kicad_pcb | tr " " _)"
  local own="$work/boards/$name"
  mkdir -- "$own" && mkdir -- "$own/home" "$own/tmp" || return 1
  cp -- "$source" "$own/board.kicad_pcb" || return 1
  HOME="$own/home" XDG_CONFIG_HOME="$own/home" KICAD_CONFIG_HOME="$own/home" TMPDIR="$own/tmp" timeout 300 kicad-cli pcb upgrade --force \
    "$own/board.kicad_pcb" >"$own/kicad.log" 2>&1 || { cat "$own/kicad.log" >&2; return 1; }
  timeout 60 "$tests" --counts "$own/board.kicad_pcb" >"$own/counts" || { cat "$own/counts" >&2; return 1; }
  sed "s/^/$name /" "$own/counts" >"$own/lines"
  rm -f -- "$own/board.kicad_pcb"
}
export -f one_board
export work tests

find "$work/source/demos" -name '*.kicad_pcb' -print0 | sort -z >"$work/list"
boards="$(tr -cd '\0' <"$work/list" | wc -c)"
[[ "$boards" -eq "$expected_boards" ]] || fail "found ${boards} boards, expected ${expected_boards}"
xargs -0 -P 4 -I{} bash -c 'one_board "$1"' _ {} <"$work/list" || fail "a board was not examined"
find "$work/boards" -name lines -exec cat {} + | LC_ALL=C sort >"$out/counts.txt"
diff -u "$repo_root/fixtures/recognition/demo-boards.txt" "$out/counts.txt" \
  || fail "the matches changed: examine them, then update fixtures/recognition/demo-boards.txt"
echo "The matches on ${boards} boards are equal to the list."
