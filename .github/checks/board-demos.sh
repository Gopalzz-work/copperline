#!/usr/bin/env bash
# Read every KiCad demonstration board with Copperline.
# Usage: board-demos.sh <copperline-executable>
#
# The boards come from the KiCad source repository at one pinned commit. Git
# checks the content against that commit. They are not part of this repository.
# Each board is copied, and the tested KiCad saves the copy in the current
# format. Copperline must read the saved copy and copy it without a change. The
# object counts in its report must be equal to a count of the lines that KiCad
# wrote: KiCad starts each object on its own line, with one tab for each level.
# Optional environment for local use:
#   COPPERLINE_KICAD_SOURCE=<url-or-path>  Another clone that has the commit.
#   COPPERLINE_BOARD_READ_ONLY=true        The format has no writer yet.
set -euo pipefail

commit='e432beac2668303194ba2040274f9e5efe773fc0'
expected_boards=19
read_only="${COPPERLINE_BOARD_READ_ONLY:-false}"
source_url="${COPPERLINE_KICAD_SOURCE:-https://gitlab.com/kicad/code/kicad.git}"

repo_root="$(cd -P "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)"
engine="$(realpath -- "${1:?Usage: board-demos.sh <copperline-executable>}")"
out="$repo_root/evidence/parts/board-demos"
rm -rf -- "$out"
mkdir -p "$out"
log="$out/board-demos.log"
: > "$log"

fail() {
  echo "board demo failure: $*" | tee -a "$log" >&2
  exit 1
}
for tool in git jq kicad-cli timeout; do
  command -v "$tool" >/dev/null 2>&1 || fail "required tool is missing: ${tool}"
done
[[ -x "$engine" ]] || fail "the engine is not executable: ${engine}"
version="$(kicad-cli version --format plain)"

work="$(mktemp -d)"
# Print the counts of the saved file as sorted JSON. This does not use the
# Copperline reader.
count_objects() {
  awk '
    BEGIN { n = split("footprint segment arc via zone gr_line gr_text pad", names, " ")
            for (i = 1; i <= n; i++) count[names[i]] = 0 }
    match($0, /^\t\([a-z_]+/) { name = substr($0, 3, RLENGTH - 2)
                                if (name in count && name != "pad") count[name]++ }
    /^\t\t\(pad / { count["pad"]++ }
    END { for (name in count) printf "%s %d\n", name, count[name] }' "$1" \
    | jq -Rn '[inputs | split(" ") | {(.[0]): (.[1] | tonumber)}] | add' | jq -Sc .
}
cleanup() { rm -rf -- "$work"; }
trap cleanup EXIT
mkdir -p "$work/source" "$work/home" "$work/boards"

git -C "$work/source" init -q
git -C "$work/source" sparse-checkout set --no-cone '/demos/**/*.kicad_pcb'
fetched=0
for attempt in 1 2 3; do
  if git -C "$work/source" fetch -q --depth 1 --filter=blob:none \
      "$source_url" "$commit" 2>> "$log"; then
    fetched=1
    break
  fi
  echo "fetch attempt ${attempt} failed" | tee -a "$log"
  sleep 5
done
[[ "$fetched" -eq 1 ]] || fail "cannot fetch the KiCad source commit ${commit}"
git -C "$work/source" config remote.origin.url "$source_url"
git -C "$work/source" config remote.origin.promisor true
git -C "$work/source" config remote.origin.partialclonefilter blob:none
git -C "$work/source" -c advice.detachedHead=false checkout -q "$commit" 2>> "$log" \
  || fail "cannot check out the demonstration boards"
[[ "$(git -C "$work/source" rev-parse HEAD)" = "$commit" ]] \
  || fail "the checked-out commit is not ${commit}"

mapfile -d '' -t boards < <(find "$work/source/demos" -type f -name '*.kicad_pcb' -print0 | sort -z)
[[ "${#boards[@]}" -eq "$expected_boards" ]] \
  || fail "expected ${expected_boards} boards, found ${#boards[@]}"

: > "$work/results.jsonl"
index=0
for board in "${boards[@]}"; do
  index=$((index + 1))
  name="${board#"$work/source/"}"
  saved="$work/boards/${index}.kicad_pcb"
  copy="$work/boards/${index}-copy.kicad_pcb"
  report="$out/${index}.json"
  cp -- "$board" "$saved"
  if ! HOME="$work/home" XDG_CONFIG_HOME="$work/home" KICAD_CONFIG_HOME="$work/home" \
      timeout 300 kicad-cli pcb upgrade --force "$saved" >> "$log" 2>&1; then
    fail "KiCad cannot save ${name}"
  fi
  if ! timeout 120 "$engine" inspect "$saved" > "$report"; then
    cat "$report" >&2
    fail "Copperline cannot read ${name}; see ${report}"
  fi
  jq -e --argjson read_only "$read_only" \
    '.ok and .board.read_only == $read_only and .skipped_items.total == 0' "$report" >/dev/null \
    || fail "the report of ${name} is not complete: ${report}"
  counted="$(count_objects "$saved")"
  reported="$(jq -Sc --argjson counted "$counted" \
    '.counts | with_entries(select(.key | in($counted)))' "$report")"
  [[ "$reported" = "$counted" ]] \
    || fail "the counts of ${name} are ${reported}, but the file has ${counted}"
  if ! timeout 120 "$engine" roundtrip "$saved" --copy "$copy" > "$work/copy.json"; then
    cat "$work/copy.json" >&2
    fail "Copperline cannot copy ${name}"
  fi
  cmp -- "$saved" "$copy" || fail "the copy of ${name} is not identical"
  jq -c --arg name "$name" \
    '{name: $name, bytes: .board.bytes, format: .board.format, counts: .counts}' \
    "$report" >> "$work/results.jsonl"
  printf '%s: %s bytes\n' "$name" "$(jq -r '.board.bytes' "$report")" | tee -a "$log"
  rm -f -- "$saved" "$copy"
done

jq -s --arg commit "$commit" --arg kicad "$version" \
  --arg revision "$(git -C "$repo_root" rev-parse HEAD)" \
  '{schema: "copperline.board-demos.v1", ok: true, revision: $revision,
    kicad: $kicad, source_commit: $commit, boards: .}' \
  "$work/results.jsonl" > "$out/result.json"
jq -e --argjson expected "$expected_boards" '(.boards | length) == $expected
    and ([.boards[].counts] | all(["footprint", "segment", "via", "zone", "pad"][] as $name
      | (map(.[$name]) | add) > 0; .))' \
  "$out/result.json" >/dev/null || fail "not every board and object type has a result"
echo "duration: ${SECONDS} s" | tee -a "$log"
echo "PASS board demos: ${index} boards; ${out}/result.json"
